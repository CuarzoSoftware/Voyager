#include <Task/Json.h>
#include <cstdlib>
#include <cstdio>
#include <cstring>

using namespace VY;

namespace
{
    struct Reader
    {
        static constexpr int MaxDepth { 16 };
        std::string_view text;
        size_t at { 0 };
        std::map<std::string, std::string> &values;

        void space() noexcept
        {
            while (at < text.size() && strchr(" \t\r\n", text[at]))
                at++;
        }

        bool take(char c) noexcept
        {
            space();

            if (at >= text.size() || text[at] != c)
                return false;

            at++;
            return true;
        }

        std::optional<unsigned> hex() noexcept
        {
            unsigned value { 0 };

            for (int i = 0; i < 4; i++, at++)
            {
                const char *digits { "0123456789abcdef" };
                const char *digit { at < text.size() && text[at] ? strchr(digits, text[at] | 0x20) : nullptr };

                if (!digit)
                    return std::nullopt;

                value = value * 16 + unsigned(digit - digits);
            }
            return value;
        }

        static void append(std::string &out, unsigned c) noexcept
        {
            if (c < 0x80)
                out += char(c);
            else if (c < 0x800)
                (out += char(0xC0 | c >> 6)) += char(0x80 | (c & 0x3F));
            else if (c < 0x10000)
                ((out += char(0xE0 | c >> 12)) += char(0x80 | (c >> 6 & 0x3F))) += char(0x80 | (c & 0x3F));
            else
                (((out += char(0xF0 | c >> 18)) += char(0x80 | (c >> 12 & 0x3F))) += char(0x80 | (c >> 6 & 0x3F))) += char(0x80 | (c & 0x3F));
        }

        std::optional<std::string> string() noexcept
        {
            if (!take('"'))
                return std::nullopt;

            std::string out;

            while (at < text.size())
            {
                const char c { text[at++] };

                if (c == '"')
                    return out;

                if (c != '\\')
                {
                    out += c;
                    continue;
                }

                if (at >= text.size())
                    break;

                switch (const char escaped { text[at++] })
                {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u':
                {
                    auto code { hex() };

                    if (!code)
                        return std::nullopt;

                    // A pair
                    if (*code >= 0xD800 && *code < 0xDC00 && text.substr(at, 2) == "\\u")
                    {
                        at += 2;
                        const auto low { hex() };

                        if (!low || *low < 0xDC00 || *low > 0xDFFF)
                            return std::nullopt;

                        code = 0x10000 + ((*code - 0xD800) << 10) + (*low - 0xDC00);
                    }
                    append(out, *code);
                    break;
                }
                default: out += escaped;
                }
            }
            return std::nullopt;
        }

        bool value(const std::string &name, int depth, bool keep) noexcept
        {
            space();

            if (at >= text.size() || depth > MaxDepth)
                return false;

            if (text[at] == '"')
            {
                auto read { string() };

                if (read && keep)
                    values[name] = std::move(*read);

                return read.has_value();
            }

            if (text[at] == '{')
                return object(name, depth, keep);

            if (take('['))
            {
                if (take(']'))
                    return true;

                do
                    if (!value({}, depth + 1, false))
                        return false;
                while (take(','));
                return take(']');
            }

            const size_t start { at };

            while (at < text.size() && (isalnum(static_cast<unsigned char>(text[at])) || strchr("+-.", text[at])))
                at++;

            const std::string word { text.substr(start, at - start) };

            if (word.empty())
                return false;

            // As if it wasn't there
            if (keep && word != "null")
                values[name] = word;

            return true;
        }

        bool object(const std::string &parent, int depth, bool keep) noexcept
        {
            if (!take('{'))
                return false;

            if (take('}'))
                return true;

            do
            {
                const auto name { string() };

                if (!name || !take(':') || !value(parent.empty() ? *name : parent + "." + *name, depth + 1, keep))
                    return false;
            }
            while (take(','));
            return take('}');
        }
    };
}

std::optional<Json> Json::Parse(std::string_view text) noexcept
{
    Json json;
    Reader reader { text, 0, json.m_values };

    if (!reader.object({}, 0, true))
        return std::nullopt;

    reader.space();
    return reader.at == text.size() ? std::optional(json) : std::nullopt;
}

const std::string &Json::operator[](const std::string &name) const noexcept
{
    static const std::string none;
    const auto it { m_values.find(name) };
    return it == m_values.end() ? none : it->second;
}

int Json::number(const std::string &name) const noexcept { return std::atoi((*this)[name].c_str()); }

std::string Json::Quoted(const std::string &text) noexcept
{
    std::string out { '"' };

    for (const char c : text)
        if (static_cast<unsigned char>(c) < 0x20)
        {
            char code[8];
            snprintf(code, sizeof(code), "\\u%04x", c);
            out += code;
        }
        else
        {
            if (c == '"' || c == '\\')
                out += '\\';
            out += c;
        }

    return out + '"';
}
