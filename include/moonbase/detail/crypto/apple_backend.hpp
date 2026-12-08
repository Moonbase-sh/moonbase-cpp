#pragma once

// Apple crypto backend — Security.framework + CommonCrypto. Used on macOS/iOS
// when MOONBASE_CRYPTO_NATIVE is set (the JUCE module), so the module needs no
// OpenSSL. RS256 verification uses SecKeyVerifySignature with the "Message"
// PKCS#1 v1.5 SHA-256 algorithm, which hashes the input internally, and the
// ECDSA halves of ML-DSA-44-ES256 and ML-DSA-65-ES384 its X9.62 SHA-256 and
// SHA-384 counterparts.

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

// MacTypes.h's global `Point` is ambiguous with juce::Point in a TU with a
// file-scope `using namespace juce;`, and MacTypes.h itself then stops parsing.
#ifndef MOONBASE_DISABLE_SYSTEM_NAME_SHIM
#pragma push_macro("Point")
#pragma push_macro("Component")
#undef Point
#undef Component
#define Point MoonbaseCarbonDummyPointName
#define Component MoonbaseCarbonDummyCompName
#endif

#include <CommonCrypto/CommonDigest.h>
#include <Security/Security.h>

#ifndef MOONBASE_DISABLE_SYSTEM_NAME_SHIM
#undef Point
#undef Component
#pragma pop_macro("Component")
#pragma pop_macro("Point")
#endif

#include "moonbase/detail/crypto/der.hpp"
#include "moonbase/errors.hpp"

namespace moonbase::detail::crypto {

inline std::array<unsigned char, 32> sha256_raw(const unsigned char* data, std::size_t length)
{
    std::array<unsigned char, 32> digest{};
    CC_SHA256(data, static_cast<CC_LONG>(length), digest.data());
    return digest;
}

inline std::array<unsigned char, 64> sha512_raw(const unsigned char* data, std::size_t length)
{
    std::array<unsigned char, 64> digest{};
    CC_SHA512(data, static_cast<CC_LONG>(length), digest.data());
    return digest;
}

namespace apple_detail {

// RAII for CoreFoundation handles (CFRelease on destruction).
template <typename T>
class cf_ref {
public:
    cf_ref() = default;
    explicit cf_ref(T ref) : ref_(ref) {}
    cf_ref(const cf_ref&) = delete;
    cf_ref& operator=(const cf_ref&) = delete;
    cf_ref(cf_ref&& other) noexcept : ref_(other.ref_) { other.ref_ = nullptr; }
    cf_ref& operator=(cf_ref&& other) noexcept
    {
        if (this != &other) {
            reset();
            ref_ = other.ref_;
            other.ref_ = nullptr;
        }
        return *this;
    }
    ~cf_ref() { reset(); }

    [[nodiscard]] T get() const noexcept { return ref_; }
    explicit operator bool() const noexcept { return ref_ != nullptr; }

private:
    void reset()
    {
        if (ref_ != nullptr) {
            CFRelease(ref_);
            ref_ = nullptr;
        }
    }
    T ref_ = nullptr;
};

inline cf_ref<CFDataRef> make_data(const unsigned char* bytes, std::size_t length)
{
    return cf_ref<CFDataRef>(
        CFDataCreate(kCFAllocatorDefault, bytes, static_cast<CFIndex>(length)));
}

} // namespace apple_detail

class rsa_public_key {
public:
    explicit rsa_public_key(const std::string& key_material)
    {
        const std::vector<unsigned char> pkcs1 = der::normalize_to_pkcs1(key_material);
        auto key_data = apple_detail::make_data(pkcs1.data(), pkcs1.size());
        if (!key_data) {
            throw license_invalid_error("Public key is not a supported RSA public key");
        }

        const void* keys[] = {kSecAttrKeyType, kSecAttrKeyClass};
        const void* values[] = {kSecAttrKeyTypeRSA, kSecAttrKeyClassPublic};
        apple_detail::cf_ref<CFDictionaryRef> attributes(
            CFDictionaryCreate(kCFAllocatorDefault, keys, values, 2,
                               &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));

        CFErrorRef error = nullptr;
        SecKeyRef key = SecKeyCreateWithData(key_data.get(), attributes.get(), &error);
        if (key == nullptr) {
            if (error != nullptr) {
                CFRelease(error);
            }
            throw license_invalid_error("Public key is not a supported RSA public key");
        }
        key_ = apple_detail::cf_ref<SecKeyRef>(key);
    }

    void verify_rs256(std::string_view signing_input,
                      const std::vector<unsigned char>& signature) const
    {
        auto message = apple_detail::make_data(
            reinterpret_cast<const unsigned char*>(signing_input.data()), signing_input.size());
        auto sig = apple_detail::make_data(signature.data(), signature.size());
        if (!message || !sig) {
            throw license_invalid_error("License token signature is not valid");
        }

        CFErrorRef error = nullptr;
        const Boolean ok = SecKeyVerifySignature(
            key_.get(),
            kSecKeyAlgorithmRSASignatureMessagePKCS1v15SHA256,
            message.get(),
            sig.get(),
            &error);
        if (error != nullptr) {
            CFRelease(error);
        }
        if (ok != true) {
            throw license_invalid_error("License token signature is not valid");
        }
    }

private:
    apple_detail::cf_ref<SecKeyRef> key_;
};

// ECDSA on P-256 with SHA-256 or on P-384 with SHA-384: the ECDSA half of
// ML-DSA-44-ES256 and of ML-DSA-65-ES384.
class ecdsa_public_key {
public:
    // The uncompressed point, 0x04 || X || Y, which is the external
    // representation SecKeyCreateWithData takes for an elliptic curve public key
    // (its length tells it the curve). Throws license_invalid_error when it is
    // not a point on the curve.
    ecdsa_public_key(der::ecdsa_curve curve, const unsigned char* point, std::size_t length)
        : curve_(curve)
    {
        if (point == nullptr || length != der::ecdsa_point_length(curve) || point[0] != 0x04) {
            throw license_invalid_error("Public key is not a supported elliptic curve public key");
        }
        auto key_data = apple_detail::make_data(point, length);
        if (!key_data) {
            throw license_invalid_error("Public key is not a supported elliptic curve public key");
        }

        const void* keys[] = {kSecAttrKeyType, kSecAttrKeyClass};
        const void* values[] = {kSecAttrKeyTypeECSECPrimeRandom, kSecAttrKeyClassPublic};
        apple_detail::cf_ref<CFDictionaryRef> attributes(
            CFDictionaryCreate(kCFAllocatorDefault, keys, values, 2,
                               &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));

        CFErrorRef error = nullptr;
        SecKeyRef key = SecKeyCreateWithData(key_data.get(), attributes.get(), &error);
        if (error != nullptr) {
            CFRelease(error);
        }
        if (key == nullptr) {
            throw license_invalid_error("Public key is not a supported elliptic curve public key");
        }
        key_ = apple_detail::cf_ref<SecKeyRef>(key);
    }

    // Whether signature (r || s) is this key's signature of the message, hashed
    // with the curve's hash. The "Message" algorithms hash the input themselves,
    // and take the signature as X9.62 DER.
    [[nodiscard]] bool verify(const unsigned char* message, std::size_t length,
                              const std::vector<unsigned char>& signature) const
    {
        if (signature.size() != 2 * der::ecdsa_coordinate_length(curve_)) {
            return false;
        }
        const std::vector<unsigned char> encoded = der::encode_ecdsa_signature(signature);
        auto data = apple_detail::make_data(message, length);
        auto sig = apple_detail::make_data(encoded.data(), encoded.size());
        if (!data || !sig) {
            return false;
        }

        CFErrorRef error = nullptr;
        const Boolean ok = SecKeyVerifySignature(
            key_.get(),
            curve_ == der::ecdsa_curve::p256 ? kSecKeyAlgorithmECDSASignatureMessageX962SHA256
                                             : kSecKeyAlgorithmECDSASignatureMessageX962SHA384,
            data.get(),
            sig.get(),
            &error);
        if (error != nullptr) {
            CFRelease(error);
        }
        return ok == true;
    }

private:
    der::ecdsa_curve curve_;
    apple_detail::cf_ref<SecKeyRef> key_;
};

} // namespace moonbase::detail::crypto
