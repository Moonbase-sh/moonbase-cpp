#pragma once

// Windows crypto backend — CNG (bcrypt). Used on Windows when
// MOONBASE_CRYPTO_NATIVE is set (the JUCE module), so the module needs no
// OpenSSL. Unlike the Apple "Message" algorithm, BCryptVerifySignature wants a
// digest computed beforehand plus, for RSA, a PKCS#1 padding descriptor.

#include <array>
#include <cstddef>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
// wingdi.h's global `Rectangle()` is ambiguous with juce::Rectangle in a TU with
// a file-scope `using namespace juce;`.
#ifndef MOONBASE_DISABLE_SYSTEM_NAME_SHIM
#pragma push_macro("Rectangle")
#undef Rectangle
#define Rectangle MoonbaseGdiDummyRectangleName
#endif

#include <windows.h>

#include <bcrypt.h>

#ifndef MOONBASE_DISABLE_SYSTEM_NAME_SHIM
#undef Rectangle
#pragma pop_macro("Rectangle")
#endif

#include "moonbase/detail/crypto/der.hpp"
#include "moonbase/errors.hpp"

namespace moonbase::detail::crypto {

namespace windows_detail {

// Hashes data with the CNG hash algorithm into digest, which must be exactly
// as long as that algorithm's digest.
inline void hash(LPCWSTR algorithm_id, const unsigned char* data, std::size_t length,
                 unsigned char* digest, std::size_t digest_length)
{
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, algorithm_id, nullptr, 0))) {
        throw license_invalid_error("Could not initialize signature verifier");
    }

    BCRYPT_HASH_HANDLE handle = nullptr;
    NTSTATUS status = BCryptCreateHash(algorithm, &handle, nullptr, 0, nullptr, 0, 0);
    if (BCRYPT_SUCCESS(status)) {
        status = BCryptHashData(handle, const_cast<PUCHAR>(reinterpret_cast<const UCHAR*>(data)),
                                static_cast<ULONG>(length), 0);
    }
    if (BCRYPT_SUCCESS(status)) {
        status = BCryptFinishHash(handle, digest, static_cast<ULONG>(digest_length), 0);
    }
    if (handle != nullptr) {
        BCryptDestroyHash(handle);
    }
    BCryptCloseAlgorithmProvider(algorithm, 0);

    if (!BCRYPT_SUCCESS(status)) {
        throw license_invalid_error("Could not initialize signature verifier");
    }
}

} // namespace windows_detail

inline std::array<unsigned char, 32> sha256_raw(const unsigned char* data, std::size_t length)
{
    std::array<unsigned char, 32> digest{};
    windows_detail::hash(BCRYPT_SHA256_ALGORITHM, data, length, digest.data(), digest.size());
    return digest;
}

inline std::array<unsigned char, 64> sha512_raw(const unsigned char* data, std::size_t length)
{
    std::array<unsigned char, 64> digest{};
    windows_detail::hash(BCRYPT_SHA512_ALGORITHM, data, length, digest.data(), digest.size());
    return digest;
}

class rsa_public_key {
public:
    explicit rsa_public_key(const std::string& key_material)
    {
        const std::vector<unsigned char> pkcs1 = der::normalize_to_pkcs1(key_material);
        const der::rsa_components components = der::parse_rsa_pkcs1(pkcs1);

        if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm_, BCRYPT_RSA_ALGORITHM, nullptr, 0))) {
            throw license_invalid_error("Public key is not a supported RSA public key");
        }

        BCRYPT_RSAKEY_BLOB header{};
        header.Magic = BCRYPT_RSAPUBLIC_MAGIC;
        header.BitLength = static_cast<ULONG>(components.modulus.size() * 8U);
        header.cbPublicExp = static_cast<ULONG>(components.exponent.size());
        header.cbModulus = static_cast<ULONG>(components.modulus.size());
        header.cbPrime1 = 0;
        header.cbPrime2 = 0;

        std::vector<unsigned char> blob(sizeof(header) + components.exponent.size()
                                        + components.modulus.size());
        std::memcpy(blob.data(), &header, sizeof(header));
        std::memcpy(blob.data() + sizeof(header), components.exponent.data(),
                    components.exponent.size());
        std::memcpy(blob.data() + sizeof(header) + components.exponent.size(),
                    components.modulus.data(), components.modulus.size());

        const NTSTATUS status = BCryptImportKeyPair(
            algorithm_, nullptr, BCRYPT_RSAPUBLIC_BLOB, &key_,
            blob.data(), static_cast<ULONG>(blob.size()), 0);
        if (!BCRYPT_SUCCESS(status)) {
            BCryptCloseAlgorithmProvider(algorithm_, 0);
            algorithm_ = nullptr;
            throw license_invalid_error("Public key is not a supported RSA public key");
        }
    }

    rsa_public_key(const rsa_public_key&) = delete;
    rsa_public_key& operator=(const rsa_public_key&) = delete;
    rsa_public_key(rsa_public_key&&) = delete;
    rsa_public_key& operator=(rsa_public_key&&) = delete;

    ~rsa_public_key()
    {
        if (key_ != nullptr) {
            BCryptDestroyKey(key_);
        }
        if (algorithm_ != nullptr) {
            BCryptCloseAlgorithmProvider(algorithm_, 0);
        }
    }

    void verify_rs256(std::string_view signing_input,
                      const std::vector<unsigned char>& signature) const
    {
        const std::array<unsigned char, 32> digest = sha256_raw(
            reinterpret_cast<const unsigned char*>(signing_input.data()), signing_input.size());

        BCRYPT_PKCS1_PADDING_INFO padding{};
        padding.pszAlgId = BCRYPT_SHA256_ALGORITHM;

        const NTSTATUS status = BCryptVerifySignature(
            key_, &padding,
            const_cast<PUCHAR>(digest.data()), static_cast<ULONG>(digest.size()),
            const_cast<PUCHAR>(signature.data()), static_cast<ULONG>(signature.size()),
            BCRYPT_PAD_PKCS1);
        if (!BCRYPT_SUCCESS(status)) {
            throw license_invalid_error("License token signature is not valid");
        }
    }

private:
    BCRYPT_ALG_HANDLE algorithm_ = nullptr;
    BCRYPT_KEY_HANDLE key_ = nullptr;
};

// ECDSA on P-256 with SHA-256 or on P-384 with SHA-384: the ECDSA half of
// ML-DSA-44-ES256 and of ML-DSA-65-ES384. CNG takes the signature as r || s
// and, as for RSA, a digest computed beforehand.
class ecdsa_public_key {
public:
    // The uncompressed point, 0x04 || X || Y. Throws license_invalid_error when
    // it is not a point on the curve: BCryptImportKeyPair validates it.
    ecdsa_public_key(der::ecdsa_curve curve, const unsigned char* point, std::size_t length)
        : curve_(curve)
    {
        if (point == nullptr || length != der::ecdsa_point_length(curve) || point[0] != 0x04) {
            throw license_invalid_error("Public key is not a supported elliptic curve public key");
        }
        const bool p256 = curve == der::ecdsa_curve::p256;
        if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(
                &algorithm_, p256 ? BCRYPT_ECDSA_P256_ALGORITHM : BCRYPT_ECDSA_P384_ALGORITHM, nullptr, 0))) {
            throw license_invalid_error("Public key is not a supported elliptic curve public key");
        }

        const std::size_t coordinates = length - 1;
        BCRYPT_ECCKEY_BLOB header{};
        header.dwMagic = p256 ? BCRYPT_ECDSA_PUBLIC_P256_MAGIC : BCRYPT_ECDSA_PUBLIC_P384_MAGIC;
        header.cbKey = static_cast<ULONG>(der::ecdsa_coordinate_length(curve));

        std::vector<unsigned char> blob(sizeof(header) + coordinates);
        std::memcpy(blob.data(), &header, sizeof(header));
        std::memcpy(blob.data() + sizeof(header), point + 1, coordinates);

        const NTSTATUS status = BCryptImportKeyPair(
            algorithm_, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key_,
            blob.data(), static_cast<ULONG>(blob.size()), 0);
        if (!BCRYPT_SUCCESS(status)) {
            BCryptCloseAlgorithmProvider(algorithm_, 0);
            algorithm_ = nullptr;
            throw license_invalid_error("Public key is not a supported elliptic curve public key");
        }
    }

    ecdsa_public_key(const ecdsa_public_key&) = delete;
    ecdsa_public_key& operator=(const ecdsa_public_key&) = delete;
    ecdsa_public_key(ecdsa_public_key&&) = delete;
    ecdsa_public_key& operator=(ecdsa_public_key&&) = delete;

    ~ecdsa_public_key()
    {
        if (key_ != nullptr) {
            BCryptDestroyKey(key_);
        }
        if (algorithm_ != nullptr) {
            BCryptCloseAlgorithmProvider(algorithm_, 0);
        }
    }

    // Whether signature (r || s) is this key's signature of the message, hashed
    // with the curve's hash.
    [[nodiscard]] bool verify(const unsigned char* message, std::size_t length,
                              const std::vector<unsigned char>& signature) const
    {
        if (signature.size() != 2 * der::ecdsa_coordinate_length(curve_)) {
            return false;
        }
        std::array<unsigned char, 48> digest{};
        std::size_t digest_length = 0;
        try {
            if (curve_ == der::ecdsa_curve::p256) {
                digest_length = 32;
                windows_detail::hash(BCRYPT_SHA256_ALGORITHM, message, length, digest.data(), digest_length);
            } else {
                digest_length = 48;
                windows_detail::hash(BCRYPT_SHA384_ALGORITHM, message, length, digest.data(), digest_length);
            }
        } catch (const std::exception&) {
            return false;
        }
        const NTSTATUS status = BCryptVerifySignature(
            key_, nullptr,
            digest.data(), static_cast<ULONG>(digest_length),
            const_cast<PUCHAR>(signature.data()), static_cast<ULONG>(signature.size()),
            0);
        return BCRYPT_SUCCESS(status);
    }

private:
    der::ecdsa_curve curve_;
    BCRYPT_ALG_HANDLE algorithm_ = nullptr;
    BCRYPT_KEY_HANDLE key_ = nullptr;
};

} // namespace moonbase::detail::crypto
