#include <Task/Crypto.h>
#include <openssl/core_names.h>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/x509.h>
#include <cstdio>
#include <memory>
#include <string_view>

using namespace VY;
using Crypto::Bytes;

static constexpr size_t PointSize { 65 }, SaltSize { 16 }, AuthSize { 16 }, TagSize { 16 };

template<auto Free>
struct Freer { template<class T> void operator()(T *object) const noexcept { Free(object); } };

using Key = std::unique_ptr<EVP_PKEY, Freer<EVP_PKEY_free>>;
using KeyContext = std::unique_ptr<EVP_PKEY_CTX, Freer<EVP_PKEY_CTX_free>>;
using CipherContext = std::unique_ptr<EVP_CIPHER_CTX, Freer<EVP_CIPHER_CTX_free>>;

static Bytes operator+(Bytes a, const Bytes &b) noexcept
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

/// With its final 0, if it's asked for with "…\0"
static Bytes Text(std::string_view text) noexcept { return { text.begin(), text.end() }; }

static Bytes Hmac(const Bytes &key, const Bytes &data) noexcept
{
    Bytes out(EVP_MAX_MD_SIZE);
    unsigned size { 0 };

    if (!HMAC(EVP_sha256(), key.data(), int(key.size()), data.data(), data.size(), out.data(), &size))
        size = 0;

    out.resize(size);
    return out;
}

/// HKDF, for up to 32 bytes.
static Bytes Derive(const Bytes &salt, const Bytes &secret, const Bytes &info, size_t size) noexcept
{
    Bytes out { Hmac(Hmac(salt, secret), info + Bytes { 1 }) };
    out.resize(size);
    return out;
}

/// The secret both ends get from the private key of one and the public one of the other.
static std::optional<Bytes> Shared(const Bytes &secret, const Bytes &point) noexcept
{
    const uint8_t *der { secret.data() };
    const Key own { d2i_AutoPrivateKey(nullptr, &der, long(secret.size())) };
    const Key other { EVP_PKEY_new() };

    // It also checks that the point is in the curve
    if (!own || !other || point.size() != PointSize || EVP_PKEY_copy_parameters(other.get(), own.get()) <= 0 ||
        EVP_PKEY_set1_encoded_public_key(other.get(), point.data(), point.size()) <= 0)
        return std::nullopt;

    const KeyContext context { EVP_PKEY_CTX_new(own.get(), nullptr) };
    size_t size { 0 };

    if (!context || EVP_PKEY_derive_init(context.get()) <= 0 || EVP_PKEY_derive_set_peer(context.get(), other.get()) <= 0 ||
        EVP_PKEY_derive(context.get(), nullptr, &size) <= 0)
        return std::nullopt;

    Bytes out(size);

    if (EVP_PKEY_derive(context.get(), out.data(), &size) <= 0)
        return std::nullopt;

    out.resize(size);
    return out;
}

/// AES-128-GCM, with its tag at the end.
static std::optional<Bytes> Open(const Bytes &key, const Bytes &nonce, const uint8_t *data, size_t size) noexcept
{
    const CipherContext context { EVP_CIPHER_CTX_new() };

    if (!context || size < TagSize)
        return std::nullopt;

    const size_t textSize { size - TagSize };
    Bytes out(textSize + 1), tag(data + textSize, data + size);
    int written { 0 }, last { 0 };

    if (EVP_DecryptInit_ex(context.get(), EVP_aes_128_gcm(), nullptr, key.data(), nonce.data()) <= 0 ||
        EVP_DecryptUpdate(context.get(), out.data(), &written, data, int(textSize)) <= 0 ||
        EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_SET_TAG, int(TagSize), tag.data()) <= 0 ||
        EVP_DecryptFinal_ex(context.get(), out.data() + written, &last) <= 0)
        return std::nullopt;

    out.resize(size_t(written + last));
    return out;
}

std::string Crypto::Base64(const Bytes &bytes) noexcept
{
    static constexpr const char *Alphabet { "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_" };
    std::string out;

    for (size_t i = 0; i < bytes.size(); i += 3)
    {
        const size_t left { std::min<size_t>(3, bytes.size() - i) };
        const unsigned group { unsigned(bytes[i]) << 16 | (left > 1 ? unsigned(bytes[i + 1]) << 8 : 0u) | (left > 2 ? unsigned(bytes[i + 2]) : 0u) };

        for (size_t c = 0; c <= left; c++)
            out += Alphabet[group >> (18 - 6 * c) & 63];
    }
    return out;
}

std::optional<Bytes> Crypto::FromBase64(const std::string &text) noexcept
{
    Bytes out;
    unsigned group { 0 };
    int bits { 0 };

    for (const char c : text)
    {
        if (c == '=')
            break;

        const int value { c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 :
                          c == '-' || c == '+' ? 62 : c == '_' || c == '/' ? 63 : -1 };

        if (value < 0)
            return std::nullopt;

        group = (group << 6 | unsigned(value)) & 0xFFFFFF;

        if ((bits += 6) >= 8)
            out.push_back(uint8_t(group >> (bits -= 8)));
    }
    return out;
}

Bytes Crypto::Random(size_t size) noexcept
{
    Bytes out(size);
    return RAND_bytes(out.data(), int(size)) > 0 ? out : Bytes {};
}

std::string Crypto::Uuid() noexcept
{
    Bytes b { Random(16) };

    if (b.empty())
        return {};

    b[6] = (b[6] & 0x0F) | 0x40;
    b[8] = (b[8] & 0x3F) | 0x80;
    std::string out;

    for (size_t i = 0; i < b.size(); i++)
    {
        char byte[3];
        snprintf(byte, sizeof(byte), "%02x", b[i]);
        out += (i == 4 || i == 6 || i == 8 || i == 10 ? "-" : "") + std::string(byte);
    }
    return out;
}

std::optional<Crypto::Keys> Crypto::Keys::Make() noexcept
{
    const Key key { EVP_EC_gen("P-256") };
    Keys keys;
    keys.auth = Random(AuthSize);
    keys.publicKey.resize(PointSize);
    size_t size { 0 };
    uint8_t *der { nullptr };
    const int derSize { key ? i2d_PrivateKey(key.get(), &der) : 0 };

    if (derSize > 0)
        keys.secret.assign(der, der + derSize);

    OPENSSL_free(der);

    if (derSize <= 0 || keys.auth.empty() ||
        EVP_PKEY_get_octet_string_param(key.get(), OSSL_PKEY_PARAM_PUB_KEY, keys.publicKey.data(), PointSize, &size) <= 0 || size != PointSize)
        return std::nullopt;

    return keys;
}

std::optional<Bytes> Crypto::Decrypt(const Keys &keys, const Bytes &message) noexcept
{
    // Salt, size of the records, and the server's public key after its size (RFC 8188)
    constexpr size_t Header { SaltSize + 4 + 1 + PointSize };

    if (message.size() <= Header + TagSize || message[SaltSize + 4] != PointSize)
        return std::nullopt;

    const Bytes salt { message.begin(), message.begin() + SaltSize }, serverKey { message.begin() + Header - PointSize, message.begin() + Header };
    const auto shared { Shared(keys.secret, serverKey) };

    if (!shared)
        return std::nullopt;

    const Bytes secret { Derive(keys.auth, *shared, Text({ "WebPush: info\0", 14 }) + keys.publicKey + serverKey, 32) };
    auto text { Open(Derive(salt, secret, Text({ "Content-Encoding: aes128gcm\0", 28 }), 16), Derive(salt, secret, Text({ "Content-Encoding: nonce\0", 24 }), 12),
                     message.data() + Header, message.size() - Header) };

    if (!text)
        return std::nullopt;

    // It ends with a 2 and any number of zeros
    while (!text->empty() && text->back() == 0)
        text->pop_back();

    if (text->empty() || text->back() != 2)
        return std::nullopt;

    text->pop_back();
    return text;
}

std::optional<Bytes> Crypto::DecryptDraft(const Keys &keys, const Bytes &salt, const Bytes &serverKey, const Bytes &message) noexcept
{
    const auto shared { Shared(keys.secret, serverKey) };

    if (!shared || salt.size() != SaltSize)
        return std::nullopt;

    const Bytes secret { Derive(keys.auth, *shared, Text({ "Content-Encoding: auth\0", 23 }), 32) };
    const Bytes context { Text({ "P-256\0", 6 }) + Bytes { 0, PointSize } + keys.publicKey + Bytes { 0, PointSize } + serverKey };
    auto text { Open(Derive(salt, secret, Text({ "Content-Encoding: aesgcm\0", 25 }) + context, 16),
                     Derive(salt, secret, Text({ "Content-Encoding: nonce\0", 24 }) + context, 12), message.data(), message.size()) };

    if (!text || text->size() < 2)
        return std::nullopt;

    // It starts with the size of its padding
    const size_t start { 2 + (size_t((*text)[0]) << 8 | (*text)[1]) };

    if (start > text->size())
        return std::nullopt;

    return Bytes { text->begin() + long(start), text->end() };
}

std::string Crypto::HeaderValue(const std::string &header, const std::string &name) noexcept
{
    for (size_t at = 0; at < header.size();)
    {
        const size_t end { std::min(header.find_first_of(";,", at), header.size()) };
        size_t start { header.find_first_not_of(' ', at) };

        if (start < end && header.compare(start, name.size() + 1, name + "=") == 0)
        {
            std::string value { header.substr(start + name.size() + 1, end - start - name.size() - 1) };
            std::erase(value, '"');
            return value;
        }
        at = end + 1;
    }
    return {};
}
