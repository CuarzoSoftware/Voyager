#ifndef VY_CRYPTO_H
#define VY_CRYPTO_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/// The encryption of push messages (RFC 8291): only the site's server and this computer can read them, the push
/// service in between can't.
namespace VY::Crypto
{
    using Bytes = std::vector<uint8_t>;

    std::string Base64(const Bytes &bytes) noexcept;             ///< For URLs, without padding
    std::optional<Bytes> FromBase64(const std::string &text) noexcept;  ///< Either alphabet, with or without padding

    Bytes Random(size_t size) noexcept;
    std::string Uuid() noexcept;

    /// Of a subscription.
    struct Keys
    {
        Bytes secret;   ///< The private key (DER)
        Bytes publicKey; ///< "p256dh", an uncompressed point
        Bytes auth;

        static std::optional<Keys> Make() noexcept;
    };

    /// "aes128gcm": all it needs is in the message.
    std::optional<Bytes> Decrypt(const Keys &keys, const Bytes &message) noexcept;

    /// "aesgcm", its first draft, which some servers still use.
    /// @param salt From the Encryption header.
    /// @param serverKey From the Crypto-Key header.
    std::optional<Bytes> DecryptDraft(const Keys &keys, const Bytes &salt, const Bytes &serverKey, const Bytes &message) noexcept;

    /// "dh" in "keyid=p256dh;dh=BNoR…,p256ecdsa=BDd3…"
    std::string HeaderValue(const std::string &header, const std::string &name) noexcept;
}

#endif // VY_CRYPTO_H
