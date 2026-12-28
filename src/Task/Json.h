#ifndef VY_JSON_H
#define VY_JSON_H

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace VY
{
    /// The little JSON the push service speaks: an object with texts, numbers and objects like it. What's inside of an
    /// object is named with a dot ("headers.encoding"). Lists are skipped.
    class Json
    {
    public:
        static std::optional<Json> Parse(std::string_view text) noexcept;

        const std::string &operator[](const std::string &name) const noexcept; ///< Empty if there isn't
        bool has(const std::string &name) const noexcept { return m_values.contains(name); }
        int number(const std::string &name) const noexcept;

        static std::string Quoted(const std::string &text) noexcept;

    private:
        std::map<std::string, std::string> m_values;
    };
}

#endif // VY_JSON_H
