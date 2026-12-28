// The encryption and the JSON of the push messages.
#include <Task/Crypto.h>
#include <Task/Json.h>
#include <cstdio>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/param_build.h>
#include <openssl/core_names.h>
#include <openssl/x509.h>

using namespace VY;

static int s_failed { 0 };
#define CHECK(condition) do { if (!(condition)) { printf("line %d: %s\n", __LINE__, #condition); s_failed++; } } while (0)

/// The keys of the RFCs are raw numbers.
static Crypto::Keys KeysOf(const std::string &secret, const std::string &publicKey, const std::string &auth)
{
    Crypto::Keys keys { {}, *Crypto::FromBase64(publicKey), *Crypto::FromBase64(auth) };
    const auto raw { *Crypto::FromBase64(secret) };
    BIGNUM *number { BN_bin2bn(raw.data(), int(raw.size()), nullptr) };
    OSSL_PARAM_BLD *builder { OSSL_PARAM_BLD_new() };
    OSSL_PARAM_BLD_push_utf8_string(builder, OSSL_PKEY_PARAM_GROUP_NAME, "P-256", 0);
    OSSL_PARAM_BLD_push_BN(builder, OSSL_PKEY_PARAM_PRIV_KEY, number);
    OSSL_PARAM_BLD_push_octet_string(builder, OSSL_PKEY_PARAM_PUB_KEY, keys.publicKey.data(), keys.publicKey.size());
    OSSL_PARAM *params { OSSL_PARAM_BLD_to_param(builder) };
    EVP_PKEY_CTX *context { EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr) };
    EVP_PKEY *key { nullptr };
    EVP_PKEY_fromdata_init(context);
    EVP_PKEY_fromdata(context, &key, EVP_PKEY_KEYPAIR, params);
    uint8_t *der { nullptr };
    const int size { i2d_PrivateKey(key, &der) };
    keys.secret.assign(der, der + size);
    OPENSSL_free(der);
    EVP_PKEY_free(key);
    EVP_PKEY_CTX_free(context);
    OSSL_PARAM_free(params);
    OSSL_PARAM_BLD_free(builder);
    BN_free(number);
    return keys;
}

int main()
{
    // RFC 8291, section 5
    const auto keys { KeysOf("q1dXpw3UpT5VOmu_cf_v6ih07Aems3njxI-JWgLcM94",
        "BCVxsr7N_eNgVRqvHtD0zTZsEc6-VV-JvLexhqUzORcxaOzi6-AYWXvTBHm4bjyPjs7Vd8pZGH6SRpkNtoIAiw4", "BTBZMqHH6r4Tts7J_aSIgg") };
    auto message { *Crypto::FromBase64("DGv6ra1nlYgDCS1FRnbzlwAAEABBBP4z9KsN6nGRTbVYI_c7VJSPQTBtkgcy27mlmlMoZIIgDll6e3vCYLocInmYWAmS6TlzAC8wEqKK6PBru3jl7A_yl95bQpu6cVPTpK4Mqgkf1CXztLVBSt2Ks3oZwbuwXPXLWyouBWLVWGNWQexSgSxsj_Qulcy4a-fN") };
    const auto text { Crypto::Decrypt(keys, message) };
    CHECK(text && std::string(text->begin(), text->end()) == "When I grow up, I want to be a watermelon");
    message.back() ^= 1;
    CHECK(!Crypto::Decrypt(keys, message));
    CHECK(!Crypto::Decrypt(keys, {}));

    // draft-ietf-webpush-encryption-04, section 5
    const auto draft { KeysOf("9FWl15_QUQAWDaD3k3l50ZBZQJ4au27F1V4F0uLSD_M",
        "BCEkBjzL8Z3C-oi2Q7oE5t2Np-p7osjGLg93qUP0wvqRT21EEWyf0cQDQcakQMqz4hQKYOQ3il2nNZct4HgAUQU", "R29vIGdvbyBnJyBqb29iIQ") };
    const auto old { Crypto::DecryptDraft(draft, *Crypto::FromBase64(Crypto::HeaderValue("keyid=\"dhkey\"; salt=\"lngarbyKfMoi9Z75xYXmkg\"", "salt")),
        *Crypto::FromBase64(Crypto::HeaderValue("keyid=dhkey; dh=\"BNoRDbb84JGm8g5Z5CFxurSqsXWJ11ItfXEWYVLE85Y7CYkDjXsIEc4aqxYaQ1G8BqkXCJ6DPpDrWtdWj_mugHU\"", "dh")),
        *Crypto::FromBase64("6nqAQUME8hNqw5J3kl8cpVVJylXKYqZOeseZG8UueKpA")) };
    CHECK(old && std::string(old->begin(), old->end()) == "I am the walrus");

    const auto made { Crypto::Keys::Make() };
    CHECK(made && made->publicKey.size() == 65 && made->auth.size() == 16);
    CHECK(Crypto::Uuid().size() == 36 && Crypto::Uuid()[14] == '4');

    for (size_t size = 0; size < 7; size++)
    {
        const auto random { Crypto::Random(size) };
        CHECK(Crypto::FromBase64(Crypto::Base64(random)) == random);
    }

    const auto json { Json::Parse(R"({"messageType":"notification","status":200,"list":[1,{"a":"b"},[]],"none":null,"headers":{"encoding":"aes128gcm"},"text":"\"\u00e1\ud83d\ude00\\"} )") };
    CHECK(json && (*json)["messageType"] == "notification" && json->number("status") == 200 && !json->has("none") && !json->has("a"));
    CHECK(json && (*json)["headers.encoding"] == "aes128gcm" && (*json)["text"] == "\"á😀\\");
    CHECK(Json::Parse("{}") && !Json::Parse("") && !Json::Parse("{") && !Json::Parse("{\"a\":}") && !Json::Parse("{\"a\":\"\\") && !Json::Parse("{\"a\":1}x"));
    CHECK(!Json::Parse("{\"a\":" + std::string(100000, '[')));
    CHECK(Json::Quoted("a\"\\\n") == "\"a\\\"\\\\\\u000a\"");

    printf(s_failed ? "%d failed\n" : "All passed\n", s_failed);
    return s_failed != 0;
}
