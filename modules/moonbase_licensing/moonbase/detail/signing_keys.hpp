#pragma once

// The public keys a license token's signature is checked against: the PEM key,
// the keys of a JWK Set, or both.
//
// A token whose header names a key in the set (its `kid`) is checked against
// that key alone, which must be for the header's `alg`. Any other token is
// checked against every key for its `alg`: tokens issued before tokens named
// their key carry no `kid`, and the PEM key has none. Keys of a kind or
// algorithm this version doesn't support are left out, so a key set can gain
// keys this version doesn't know without breaking it.
// tests/vectors/signature-vectors.json holds every Moonbase SDK to the same rules.

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "moonbase/detail/base64.hpp"
#include "moonbase/detail/crypto/crypto.hpp"
#include "moonbase/detail/mldsa/mldsa_verify.h"
#include "moonbase/errors.hpp"

namespace moonbase::detail {

// RS256: RSASSA-PKCS1-v1_5 with SHA-256, the algorithm Moonbase has always
// signed with.
inline constexpr std::string_view rs256_algorithm = "RS256";

// A composite of ML-DSA (FIPS 204) and ECDSA from RFC 10073, as
// draft-ietf-jose-pq-composite-sigs names and encodes it for JOSE. A signature
// holds only when both halves verify, so it stands as long as either algorithm
// does.
struct composite_algorithm {
    using mldsa_verify_function = int (*)(const unsigned char*, std::size_t,
                                          const unsigned char*, std::size_t,
                                          const unsigned char*, std::size_t,
                                          const unsigned char*, std::size_t);
    enum class prehash { sha256, sha512 };

    std::string_view name;    // the JOSE alg
    std::string_view label;   // the composite's label, also the ML-DSA context string
    prehash message_hash;     // PH, which hashes the message into M'
    std::size_t mldsa_public_key_length;
    std::size_t mldsa_signature_length;
    mldsa_verify_function mldsa_verify;
    crypto::der::ecdsa_curve curve;
};

// RFC 10073's MLDSA65-ECDSA-P384-SHA512, the post-quantum key Moonbase gives
// accounts.
inline constexpr composite_algorithm mldsa65_es384 = {
    "ML-DSA-65-ES384", "COMPSIG-MLDSA65-ECDSA-P384-SHA512", composite_algorithm::prehash::sha512,
    1952, 3309, &moonbase_mldsa65_verify, crypto::der::ecdsa_curve::p384};

// RFC 10073's MLDSA44-ECDSA-P256-SHA256, which accounts were given before it.
inline constexpr composite_algorithm mldsa44_es256 = {
    "ML-DSA-44-ES256", "COMPSIG-MLDSA44-ECDSA-P256-SHA256", composite_algorithm::prehash::sha256,
    1312, 2420, &moonbase_mldsa44_verify, crypto::der::ecdsa_curve::p256};

inline constexpr const composite_algorithm* composite_algorithms[] = {&mldsa65_es384, &mldsa44_es256};

// The composite by its JOSE name, or nullptr for any other algorithm.
[[nodiscard]] inline const composite_algorithm* find_composite_algorithm(std::string_view algorithm)
{
    for (const auto* composite : composite_algorithms) {
        if (algorithm == composite->name) {
            return composite;
        }
    }
    return nullptr;
}

// The token signature algorithms this SDK verifies: RS256 and the composites above.
[[nodiscard]] inline bool is_supported_signature_algorithm(std::string_view algorithm)
{
    return algorithm == rs256_algorithm || find_composite_algorithm(algorithm) != nullptr;
}

// Whether the token is a JWS in compact form with a signature: three base64url
// segments, without padding. base64url_decode is lenient (it takes padding, the
// standard alphabet, whitespace and impossible lengths), so anything else is
// refused before decoding.
[[nodiscard]] inline bool is_compact_jws(std::string_view token)
{
    std::size_t segments = 1;
    std::size_t length = 0;
    for (const char c : token) {
        if (c == '.') {
            if (length == 0 || length % 4 == 1) {
                return false;
            }
            ++segments;
            length = 0;
            continue;
        }
        const bool base64url = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
            || c == '-' || c == '_';
        if (!base64url) {
            return false;
        }
        ++length;
    }
    return segments == 3 && length > 0 && length % 4 != 1;
}

// One key the token's signature can be checked against.
class verification_key {
public:
    verification_key(std::optional<std::string> kid, std::string_view algorithm)
        : kid_(std::move(kid)), algorithm_(algorithm)
    {
    }
    verification_key(const verification_key&) = delete;
    verification_key& operator=(const verification_key&) = delete;
    virtual ~verification_key() = default;

    [[nodiscard]] const std::optional<std::string>& kid() const noexcept { return kid_; }
    [[nodiscard]] std::string_view algorithm() const noexcept { return algorithm_; }

    // Whether signature is this key's signature of signing_input. Never throws.
    [[nodiscard]] virtual bool verify(std::string_view signing_input,
                                      const std::vector<unsigned char>& signature) const = 0;

private:
    std::optional<std::string> kid_;
    std::string_view algorithm_;
};

// An RS256 key.
class rs256_verification_key final : public verification_key {
public:
    // key_material: PEM (SPKI or PKCS#1) or base64 DER, as rsa_public_key takes it.
    rs256_verification_key(std::optional<std::string> kid, const std::string& key_material)
        : verification_key(std::move(kid), rs256_algorithm), key_(key_material)
    {
    }

    [[nodiscard]] bool verify(std::string_view signing_input,
                              const std::vector<unsigned char>& signature) const override
    {
        try {
            key_.verify_rs256(signing_input, signature);
            return true;
        } catch (const std::exception&) {
            return false;
        }
    }

private:
    rsa_public_key key_;
};

// A key for one of the composite algorithms. The ML-DSA half goes through the
// bundled mldsa-native, the ECDSA half through the platform's crypto backend.
class composite_verification_key final : public verification_key {
public:
    // The key in its JOSE encoding (a JWK's `pub`): the ML-DSA public key
    // followed by the uncompressed point. Throws license_invalid_error when it
    // is not one.
    composite_verification_key(const composite_algorithm& algorithm, std::optional<std::string> kid,
                               const std::vector<unsigned char>& public_key)
        : verification_key(std::move(kid), algorithm.name),
          algorithm_(algorithm),
          mldsa_(mldsa_part(algorithm, public_key)),
          ecdsa_(algorithm.curve, public_key.data() + algorithm.mldsa_public_key_length,
                 public_key.size() - algorithm.mldsa_public_key_length)
    {
    }

    [[nodiscard]] bool verify(std::string_view signing_input,
                              const std::vector<unsigned char>& signature) const override
    {
        // The ML-DSA signature, then the ECDSA one as DER.
        const std::size_t mldsa_length = algorithm_.mldsa_signature_length;
        if (signature.size() <= mldsa_length) {
            return false;
        }
        const auto ecdsa_signature = crypto::der::ecdsa_signature_to_fixed(
            signature.data() + mldsa_length, signature.size() - mldsa_length, algorithm_.curve);
        if (!ecdsa_signature) {
            return false;
        }

        try {
            const auto message = message_representative(signing_input);
            const bool mldsa_valid = algorithm_.mldsa_verify(
                signature.data(), mldsa_length,
                message.data(), message.size(),
                reinterpret_cast<const unsigned char*>(algorithm_.label.data()), algorithm_.label.size(),
                mldsa_.data(), mldsa_.size()) == 0;
            const bool ecdsa_valid = ecdsa_.verify(message.data(), message.size(), *ecdsa_signature);
            return mldsa_valid && ecdsa_valid;
        } catch (const std::exception&) {
            return false;
        }
    }

private:
    // M' = Prefix || Label || len(ctx) || ctx || PH(M), from RFC 10073, with
    // the empty context JOSE always uses.
    [[nodiscard]] std::vector<unsigned char> message_representative(std::string_view signing_input) const
    {
        static constexpr std::string_view prefix = "CompositeAlgorithmSignatures2025";
        const auto* input = reinterpret_cast<const unsigned char*>(signing_input.data());

        std::vector<unsigned char> message(prefix.begin(), prefix.end());
        message.insert(message.end(), algorithm_.label.begin(), algorithm_.label.end());
        message.push_back(0x00);
        if (algorithm_.message_hash == composite_algorithm::prehash::sha256) {
            const auto digest = crypto::sha256_raw(input, signing_input.size());
            message.insert(message.end(), digest.begin(), digest.end());
        } else {
            const auto digest = crypto::sha512_raw(input, signing_input.size());
            message.insert(message.end(), digest.begin(), digest.end());
        }
        return message;
    }

    static std::vector<unsigned char> mldsa_part(const composite_algorithm& algorithm,
                                                 const std::vector<unsigned char>& public_key)
    {
        const std::size_t length = algorithm.mldsa_public_key_length;
        if (public_key.size() != length + crypto::der::ecdsa_point_length(algorithm.curve)
            || public_key[length] != 0x04) {
            throw license_invalid_error("Public key is not a supported " + std::string(algorithm.name)
                                        + " public key");
        }
        return {public_key.begin(), public_key.begin() + static_cast<std::ptrdiff_t>(length)};
    }

    const composite_algorithm& algorithm_;
    std::vector<unsigned char> mldsa_;
    ecdsa_public_key ecdsa_;
};

class signing_key_set {
public:
    // public_key: an RSA public key as PEM, as Moonbase has always given it.
    // key_set: a JWK Set (or a single JWK) as JSON, as
    // https://<account-id>.moonbase.sh/api/key/jwks/licenses serves it.
    //
    // Either may be blank. Throws license_invalid_error when the PEM can't be
    // read, and configuration_error when the key set can't be read or neither
    // gives a key this version can verify with.
    signing_key_set(const std::string& public_key, const std::optional<std::string>& key_set)
    {
        if (!is_blank(public_key)) {
            keys_.push_back(std::make_shared<rs256_verification_key>(std::nullopt, public_key));
        }

        const bool has_key_set = key_set && !is_blank(*key_set);
        if (has_key_set) {
            read_key_set(*key_set);
        }

        if (keys_.empty()) {
            throw configuration_error(has_key_set
                ? "The key set has no key this version of moonbase-cpp can verify with"
                : "A public key or a key set must be given");
        }
    }

    // The kids of the keys in the set this version can verify with, in the
    // order the key set lists them, each once.
    [[nodiscard]] std::vector<std::string> key_ids() const
    {
        std::vector<std::string> ids;
        for (const auto& key : keys_) {
            if (key->kid() && std::find(ids.begin(), ids.end(), *key->kid()) == ids.end()) {
                ids.push_back(*key->kid());
            }
        }
        return ids;
    }

    // Whether a key in the set verifies the signature of a token whose header
    // carries this alg and kid. The header's alg only chooses among these keys.
    [[nodiscard]] bool verifies(std::string_view algorithm,
                                const std::optional<std::string>& kid,
                                std::string_view signing_input,
                                const std::vector<unsigned char>& signature) const
    {
        if (kid) {
            for (const auto& key : keys_) {
                if (key->kid() == kid) {
                    return key->algorithm() == algorithm && key->verify(signing_input, signature);
                }
            }
        }
        for (const auto& key : keys_) {
            if (key->algorithm() == algorithm && key->verify(signing_input, signature)) {
                return true;
            }
        }
        return false;
    }

    // Whether a key in the set verifies the token's signature. The payload is
    // not read.
    [[nodiscard]] bool is_signed_by(std::string_view token) const
    {
        if (!is_compact_jws(token)) {
            return false;
        }
        const auto first = token.find('.');
        const auto second = token.find('.', first + 1);
        const auto encoded_header = token.substr(0, first);

        std::string algorithm;
        std::optional<std::string> kid;
        std::vector<unsigned char> signature;
        try {
            const auto header = nlohmann::json::parse(bytes_to_string(base64url_decode(encoded_header)));
            if (!header.is_object() || !header.contains("alg") || !header.at("alg").is_string()) {
                return false;
            }
            algorithm = header.at("alg").get<std::string>();
            if (header.contains("kid") && header.at("kid").is_string()) {
                kid = header.at("kid").get<std::string>();
            }
            signature = base64url_decode(token.substr(second + 1));
        } catch (const std::exception&) {
            return false;
        }
        return verifies(algorithm, kid, token.substr(0, second), signature);
    }

private:
    static bool is_blank(std::string_view text)
    {
        for (const char c : text) {
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '\f' && c != '\v') {
                return false;
            }
        }
        return true;
    }

    void read_key_set(const std::string& text)
    {
        nlohmann::json value;
        try {
            value = nlohmann::json::parse(text);
        } catch (const nlohmann::json::exception&) {
            throw configuration_error("The key set is not valid JSON");
        }

        if (value.is_object() && value.contains("keys") && value.at("keys").is_array()) {
            for (const auto& key : value.at("keys")) {
                if (auto read = read_key(key)) {
                    keys_.push_back(std::move(read));
                }
            }
        } else if (value.is_object() && value.contains("kty") && value.at("kty").is_string()) {
            if (auto read = read_key(value)) {
                keys_.push_back(std::move(read));
            }
        } else {
            throw configuration_error(
                "The key set must be a JWK Set, with its keys under \"keys\", or a single JWK");
        }
    }

    // The key, or nullptr when it is of a kind or algorithm this version doesn't
    // verify with, or can't be read: one bad entry must not take the set's other
    // keys down with it.
    static std::shared_ptr<const verification_key> read_key(const nlohmann::json& key)
    {
        if (!key.is_object()) {
            return nullptr;
        }
        const auto text = [&key](const char* name) -> std::optional<std::string> {
            if (key.contains(name) && key.at(name).is_string()) {
                return key.at(name).get<std::string>();
            }
            return std::nullopt;
        };

        const auto use = text("use");
        if (use && *use != "sig") {
            return nullptr;
        }

        const auto kty = text("kty");
        const auto alg = text("alg");
        const auto kid = text("kid");
        try {
            if (kty == "RSA" && (!alg || *alg == rs256_algorithm)) {
                const auto n = text("n");
                const auto e = text("e");
                if (n && e && !n->empty() && !e->empty()) {
                    const auto der = crypto::der::encode_rsa_pkcs1(base64url_decode(*n), base64url_decode(*e));
                    return std::make_shared<rs256_verification_key>(kid, base64_encode(der));
                }
            }
            const auto* composite = kty == "AKP" && alg ? find_composite_algorithm(*alg) : nullptr;
            if (const auto pub = text("pub"); composite && pub && !pub->empty()) {
                return std::make_shared<composite_verification_key>(*composite, kid, base64url_decode(*pub));
            }
        } catch (const std::exception&) {
            return nullptr;
        }
        return nullptr;
    }

    std::vector<std::shared_ptr<const verification_key>> keys_;
};

} // namespace moonbase::detail
