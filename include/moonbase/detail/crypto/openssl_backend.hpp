#pragma once

// OpenSSL crypto backend — the default. Selected unless a different
// MOONBASE_CRYPTO_BACKEND is configured. This is the path existing non-JUCE
// consumers (and the test suite) compile, so its behavior and error messages
// are kept identical to the original inline implementation in validator.hpp.

#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <openssl/evp.h>
#include <openssl/rsa.h>
#include <openssl/sha.h>
#include <openssl/x509.h>

#include "moonbase/detail/base64.hpp"
#include "moonbase/detail/crypto/der.hpp"
#include "moonbase/errors.hpp"

namespace moonbase::detail::crypto {

inline std::array<unsigned char, 32> sha256_raw(const unsigned char* data, std::size_t length)
{
    std::array<unsigned char, 32> digest{};
    SHA256(data, length, digest.data());
    return digest;
}

inline std::array<unsigned char, 64> sha512_raw(const unsigned char* data, std::size_t length)
{
    std::array<unsigned char, 64> digest{};
    SHA512(data, length, digest.data());
    return digest;
}

namespace openssl_detail {

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif

using evp_pkey_ptr = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
using evp_md_ctx_ptr = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;

inline evp_pkey_ptr make_empty_pkey()
{
    return evp_pkey_ptr(nullptr, EVP_PKEY_free);
}

inline evp_pkey_ptr read_der_public_key(const std::vector<unsigned char>& der)
{
    const unsigned char* cursor = der.data();
    if (auto* pkey = d2i_PUBKEY(nullptr, &cursor, static_cast<long>(der.size()))) {
        return evp_pkey_ptr(pkey, EVP_PKEY_free);
    }

    cursor = der.data();
    if (auto* rsa = d2i_RSAPublicKey(nullptr, &cursor, static_cast<long>(der.size()))) {
        auto* pkey = EVP_PKEY_new();
        if (!pkey) {
            RSA_free(rsa);
            throw license_invalid_error("Could not allocate RSA public key");
        }
        if (EVP_PKEY_assign_RSA(pkey, rsa) != 1) {
            RSA_free(rsa);
            EVP_PKEY_free(pkey);
            throw license_invalid_error("Could not assign RSA public key");
        }
        return evp_pkey_ptr(pkey, EVP_PKEY_free);
    }

    return make_empty_pkey();
}

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// The key text goes through the same decoder as the Apple and Windows backends
// rather than OpenSSL's PEM reader, which rejects an indented armor line, so
// every platform accepts the same key strings.
//
// Only an RSA key: EVP_DigestVerify checks with whatever algorithm the key is
// for, so a key of another type would verify another algorithm's signatures
// under an RS256 header.
inline evp_pkey_ptr load_public_key(const std::string& public_key)
{
    try {
        auto pkey = read_der_public_key(der::decode_key_bytes(public_key));
        if (pkey && EVP_PKEY_base_id(pkey.get()) == EVP_PKEY_RSA) {
            return pkey;
        }
    } catch (const std::exception&) {
    }

    throw license_invalid_error("Public key is not a supported RSA public key");
}

// An elliptic curve public key from its uncompressed point (0x04 || X || Y),
// read as the SubjectPublicKeyInfo it is the last part of. d2i_PUBKEY refuses a
// point that is not on the curve. Works the same on OpenSSL 1.1 and 3.x.
inline evp_pkey_ptr load_ec_point(der::ecdsa_curve curve, const unsigned char* point, std::size_t length)
{
    // SEQUENCE { SEQUENCE { id-ecPublicKey, prime256v1 }, BIT STRING (66 bytes) }
    static constexpr unsigned char p256_prefix[] = {
        0x30, 0x59, 0x30, 0x13, 0x06, 0x07, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01,
        0x06, 0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07, 0x03, 0x42, 0x00};
    // SEQUENCE { SEQUENCE { id-ecPublicKey, secp384r1 }, BIT STRING (98 bytes) }
    static constexpr unsigned char p384_prefix[] = {
        0x30, 0x76, 0x30, 0x10, 0x06, 0x07, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01,
        0x06, 0x05, 0x2b, 0x81, 0x04, 0x00, 0x22, 0x03, 0x62, 0x00};

    if (point == nullptr || length != der::ecdsa_point_length(curve) || point[0] != 0x04) {
        throw license_invalid_error("Public key is not a supported elliptic curve public key");
    }
    std::vector<unsigned char> spki = curve == der::ecdsa_curve::p256
        ? std::vector<unsigned char>(p256_prefix, p256_prefix + sizeof(p256_prefix))
        : std::vector<unsigned char>(p384_prefix, p384_prefix + sizeof(p384_prefix));
    spki.insert(spki.end(), point, point + length);

    const unsigned char* cursor = spki.data();
    evp_pkey_ptr pkey(d2i_PUBKEY(nullptr, &cursor, static_cast<long>(spki.size())), EVP_PKEY_free);
    if (!pkey || EVP_PKEY_base_id(pkey.get()) != EVP_PKEY_EC) {
        throw license_invalid_error("Public key is not a supported elliptic curve public key");
    }
    return pkey;
}

} // namespace openssl_detail

class rsa_public_key {
public:
    explicit rsa_public_key(const std::string& key_material)
        : key_(openssl_detail::load_public_key(key_material))
    {
    }

    void verify_rs256(std::string_view signing_input,
                      const std::vector<unsigned char>& signature) const
    {
        openssl_detail::evp_md_ctx_ptr ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
        if (!ctx) {
            throw license_invalid_error("Could not initialize signature verifier");
        }

        if (EVP_DigestVerifyInit(ctx.get(), nullptr, EVP_sha256(), nullptr, key_.get()) != 1 ||
            EVP_DigestVerifyUpdate(ctx.get(), signing_input.data(), signing_input.size()) != 1 ||
            EVP_DigestVerifyFinal(ctx.get(), signature.data(), signature.size()) != 1) {
            throw license_invalid_error("License token signature is not valid");
        }
    }

private:
    openssl_detail::evp_pkey_ptr key_;
};

// ECDSA on P-256 with SHA-256 or on P-384 with SHA-384: the ECDSA half of
// ML-DSA-44-ES256 and of ML-DSA-65-ES384.
class ecdsa_public_key {
public:
    // The uncompressed point, 0x04 || X || Y. Throws license_invalid_error when
    // it is not a point on the curve.
    ecdsa_public_key(der::ecdsa_curve curve, const unsigned char* point, std::size_t length)
        : curve_(curve), key_(openssl_detail::load_ec_point(curve, point, length))
    {
    }

    // Whether signature (r || s) is this key's signature of the message, hashed
    // with the curve's hash.
    [[nodiscard]] bool verify(const unsigned char* message, std::size_t length,
                              const std::vector<unsigned char>& signature) const
    {
        if (signature.size() != 2 * der::ecdsa_coordinate_length(curve_)) {
            return false;
        }
        const std::vector<unsigned char> encoded = der::encode_ecdsa_signature(signature);
        const EVP_MD* hash = curve_ == der::ecdsa_curve::p256 ? EVP_sha256() : EVP_sha384();
        openssl_detail::evp_md_ctx_ptr ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
        return ctx
            && EVP_DigestVerifyInit(ctx.get(), nullptr, hash, nullptr, key_.get()) == 1
            && EVP_DigestVerifyUpdate(ctx.get(), message, length) == 1
            && EVP_DigestVerifyFinal(ctx.get(), encoded.data(), encoded.size()) == 1;
    }

private:
    der::ecdsa_curve curve_;
    openssl_detail::evp_pkey_ptr key_;
};

} // namespace moonbase::detail::crypto
