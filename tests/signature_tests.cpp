// Checking a license token's signature against the configured keys: the shared
// conformance vectors, a PEM key beside or in place of a JWK Set, choosing the
// key by kid, both halves of an ML-DSA-44-ES256 or ML-DSA-65-ES384 signature,
// and the x-mb-signing-keys header that tells Moonbase which keys the app can
// verify.
//
// tests/vectors/signature-vectors.json is vendored verbatim from
// @moonbase.sh/licensing. Moonbase and every SDK must agree on every case.

#include <doctest/doctest.h>

#include <algorithm>
#include <deque>
#include <fstream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <openssl/evp.h>

#include <nlohmann/json.hpp>

#include "moonbase/client.hpp"
#include "moonbase/detail/base64.hpp"
#include "moonbase/detail/crypto/der.hpp"
#include "moonbase/detail/signing_keys.hpp"
#include "moonbase/device_id_resolver.hpp"
#include "moonbase/licensing.hpp"
#include "moonbase/validator.hpp"

#include "test_helpers.hpp"

#ifndef MOONBASE_SIGNATURE_VECTORS_PATH
#error "MOONBASE_SIGNATURE_VECTORS_PATH must be defined (see CMakeLists.txt)"
#endif

using namespace moonbase;
using moonbase::detail::signing_key_set;

namespace {

const nlohmann::json& vectors()
{
    static const nlohmann::json loaded = [] {
        std::ifstream file(MOONBASE_SIGNATURE_VECTORS_PATH);
        REQUIRE_MESSAGE(file.is_open(), "cannot open " MOONBASE_SIGNATURE_VECTORS_PATH);
        nlohmann::json json;
        file >> json;
        return json;
    }();
    return loaded;
}

std::string vector_key_set()
{
    return vectors().at("keySet").dump();
}

const nlohmann::json& vector_case(const std::string& description)
{
    for (const auto& item : vectors().at("cases")) {
        if (item.at("description").get<std::string>() == description) {
            return item;
        }
    }
    FAIL("no vector case named \"" << description << "\"");
    throw std::logic_error("unreachable");
}

const nlohmann::json& vector_key(const std::string& kid)
{
    for (const auto& key : vectors().at("keySet").at("keys")) {
        if (key.value("kid", "") == kid) {
            return key;
        }
    }
    FAIL("no vector key with kid \"" << kid << "\"");
    throw std::logic_error("unreachable");
}

// The key set's key for alg.
const nlohmann::json& vector_key_for(const std::string& alg)
{
    for (const auto& key : vectors().at("keySet").at("keys")) {
        if (key.value("alg", "") == alg) {
            return key;
        }
    }
    FAIL("no vector key for " << alg);
    throw std::logic_error("unreachable");
}

// A compact JWS taken apart: what was signed, the signature, and the header's alg and kid.
struct split_token {
    std::string signing_input;
    std::vector<unsigned char> signature;
    std::string algorithm;
    std::optional<std::string> kid;
};

split_token split(const std::string& token)
{
    const auto first = token.find('.');
    const auto second = token.find('.', first + 1);
    const auto header = nlohmann::json::parse(detail::bytes_to_string(detail::base64url_decode(token.substr(0, first))));
    split_token result;
    result.signing_input = token.substr(0, second);
    result.signature = detail::base64url_decode(token.substr(second + 1));
    result.algorithm = header.at("alg").get<std::string>();
    if (header.contains("kid")) {
        result.kid = header.at("kid").get<std::string>();
    }
    return result;
}

nlohmann::json key_set_of(std::vector<nlohmann::json> keys)
{
    return {{"keys", std::move(keys)}};
}

nlohmann::json rs256_header(const std::optional<std::string>& kid)
{
    nlohmann::json header = {{"alg", "RS256"}, {"typ", "JWT"}};
    if (kid) {
        header["kid"] = *kid;
    }
    return header;
}

// A token with only the claims the vectors' tokens carry.
std::string bare_token(EVP_PKEY* key, const std::optional<std::string>& kid)
{
    return tests::make_token(key, {{"iss", "signature-vectors"}, {"aud", "signature-vectors"}}, rs256_header(kid));
}

licensing_options options_with(std::string public_key,
                               std::optional<std::string> key_set,
                               std::string product_id = "demo-app")
{
    licensing_options options;
    options.endpoint = "https://demo.moonbase.sh";
    options.product_id = std::move(product_id);
    options.public_key = std::move(public_key);
    options.key_set = std::move(key_set);
    options.target_platform = platform::unknown;
    return options;
}

std::shared_ptr<license_validator> make_validator(licensing_options options)
{
    return std::make_shared<license_validator>(
        std::move(options), std::make_shared<static_device_id_resolver>("device-name", "device-id"));
}

// Why the validator turned the token down, or empty when it took it.
std::string rejection(const license_validator& validator, const std::string& token)
{
    try {
        (void)validator.validate_token(token);
    } catch (const std::exception& error) {
        return error.what();
    }
    return {};
}

bool is_signature_rejection(const std::string& message)
{
    return message == "License token is malformed" || message == "License token algorithm is not supported"
        || message == "License token signature is not valid";
}

std::vector<unsigned char> bytes(std::initializer_list<int> values)
{
    std::vector<unsigned char> result;
    for (const int value : values) {
        result.push_back(static_cast<unsigned char>(value));
    }
    return result;
}

using detail::crypto::der::ecdsa_curve;

std::optional<std::vector<unsigned char>> to_fixed(const std::vector<unsigned char>& der,
                                                   ecdsa_curve curve = ecdsa_curve::p256)
{
    return detail::crypto::der::ecdsa_signature_to_fixed(der.data(), der.size(), curve);
}

// A composite token whose signature holds, and what it is made of.
struct composite_case {
    const char* algorithm;
    const char* description;  // a valid case naming its key
    std::size_t mldsa_signature_length;
    std::size_t mldsa_public_key_length;
    ecdsa_curve curve;
};

composite_case mldsa44_es256_case()
{
    return {"ML-DSA-44-ES256", "ML-DSA-44-ES256, naming its key", 2420, 1312, ecdsa_curve::p256};
}

composite_case mldsa65_es384_case()
{
    return {"ML-DSA-65-ES384", "ML-DSA-65-ES384, naming its key", 3309, 1952, ecdsa_curve::p384};
}

// Changing either half of the signature, or what was signed, breaks it.
void check_both_halves_are_needed(const composite_case& composite)
{
    CAPTURE(composite.algorithm);
    const signing_key_set keys("", vector_key_set());
    const auto token = split(vector_case(composite.description).at("token").get<std::string>());
    const std::size_t mldsa_length = composite.mldsa_signature_length;
    REQUIRE(token.algorithm == composite.algorithm);
    REQUIRE(token.signature.size() > mldsa_length + 8);

    const auto verifies = [&](const std::vector<unsigned char>& signature) {
        return keys.verifies(token.algorithm, token.kid, token.signing_input, signature);
    };
    REQUIRE(verifies(token.signature));

    // A byte of the ML-DSA half changed.
    auto changed = token.signature;
    changed[100] ^= 0x01;
    CHECK_FALSE(verifies(changed));

    // A byte of the ECDSA half's r changed. 30 len 02 rlen r...: a byte well
    // inside r, so the DER still reads.
    changed = token.signature;
    changed[mldsa_length + 4 + 8] ^= 0x01;
    REQUIRE(to_fixed({changed.begin() + static_cast<std::ptrdiff_t>(mldsa_length), changed.end()}, composite.curve)
                .has_value());
    CHECK_FALSE(verifies(changed));

    // The ECDSA half left out, or the ML-DSA half.
    const auto split_at = token.signature.begin() + static_cast<std::ptrdiff_t>(mldsa_length);
    CHECK_FALSE(verifies({token.signature.begin(), split_at}));
    CHECK_FALSE(verifies({split_at, token.signature.end()}));

    // A byte appended.
    changed = token.signature;
    changed.push_back(0x00);
    CHECK_FALSE(verifies(changed));

    // Another signing input.
    CHECK_FALSE(keys.verifies(token.algorithm, token.kid, token.signing_input + "x", token.signature));
}

// A key that is too short, has a compressed point, or a point off the curve is
// left out of the set, and the set's other keys still load.
void check_malformed_composite_keys_are_left_out(const composite_case& composite, const nlohmann::json& rsa)
{
    CAPTURE(composite.algorithm);
    const auto token = split(vector_case(composite.description).at("token").get<std::string>());
    const auto key = vector_key(*token.kid);
    const auto pub = detail::base64url_decode(key.at("pub").get<std::string>());
    const std::size_t mldsa_length = composite.mldsa_public_key_length;
    REQUIRE(pub.size() == mldsa_length + detail::crypto::der::ecdsa_point_length(composite.curve));

    const auto with_pub = [&key](std::vector<unsigned char> value, const std::string& kid) {
        auto copy = key;
        copy["pub"] = detail::base64url_encode(value.data(), value.size());
        copy["kid"] = kid;
        return copy;
    };
    auto short_key = pub;
    short_key.pop_back();
    auto compressed_point = pub;
    compressed_point[mldsa_length] = 0x02;
    auto off_curve = pub;
    off_curve.back() ^= 0x01;

    const signing_key_set keys("", key_set_of({
        with_pub(short_key, "short"),
        with_pub(compressed_point, "compressed"),
        with_pub(off_curve, "off-curve"),
        rsa,
    }).dump());
    CHECK(keys.key_ids() == std::vector<std::string>{rsa.at("kid").get<std::string>()});
}

} // namespace

TEST_CASE("signature vectors: every case")
{
    const signing_key_set keys("", vector_key_set());

    CHECK(keys.key_ids() == vectors().at("supportedKeyIds").get<std::vector<std::string>>());

    for (const auto& item : vectors().at("cases")) {
        const auto description = item.at("description").get<std::string>();
        CAPTURE(description);
        CHECK(keys.is_signed_by(item.at("token").get<std::string>()) == item.at("valid").get<bool>());
    }
}

TEST_CASE("signature vectors: RFC 10073's raw signatures")
{
    // A key for the alg, from pub, verifies each over the message as it would a
    // token's signing input.
    const auto& raw = vectors().at("rawSignatures");
    REQUIRE(raw.size() >= 6);
    for (const auto& item : raw) {
        const auto description = item.at("description").get<std::string>();
        CAPTURE(description);
        const auto* composite = detail::find_composite_algorithm(item.at("alg").get<std::string>());
        REQUIRE(composite != nullptr);
        const detail::composite_verification_key key(
            *composite, std::nullopt, detail::base64url_decode(item.at("pub").get<std::string>()));
        const auto message = detail::bytes_to_string(detail::base64url_decode(item.at("message").get<std::string>()));
        const auto signature = detail::base64url_decode(item.at("signature").get<std::string>());
        CHECK(key.verify(message, signature) == item.at("valid").get<bool>());
    }
}

TEST_CASE("signature vectors: the validator checks the signature the same way")
{
    // The vectors' tokens are not licenses, so a token whose signature holds
    // is turned down later, for its claims, and only one whose signature doesn't
    // is turned down for its form, its algorithm or its signature.
    const auto validator = make_validator(options_with("", vector_key_set(), "signature-vectors"));

    for (const auto& item : vectors().at("cases")) {
        const auto description = item.at("description").get<std::string>();
        CAPTURE(description);
        const auto message = rejection(*validator, item.at("token").get<std::string>());
        CAPTURE(message);
        CHECK_FALSE(message.empty());
        CHECK(is_signature_rejection(message) == !item.at("valid").get<bool>());
    }
}

TEST_CASE("ML-DSA-44-ES256 holds only when both halves verify")
{
    check_both_halves_are_needed(mldsa44_es256_case());
}

TEST_CASE("ML-DSA-65-ES384 holds only when both halves verify")
{
    check_both_halves_are_needed(mldsa65_es384_case());
}

TEST_CASE("a token naming a key in the set is checked against that key alone")
{
    const auto first = tests::generate_key();
    const auto second = tests::generate_key();
    const auto outsider = tests::generate_key();
    const signing_key_set keys(
        "", key_set_of({tests::rsa_public_jwk(first.key.get(), "first"), tests::rsa_public_jwk(second.key.get(), "second")}).dump());

    CHECK(keys.key_ids() == std::vector<std::string>{"first", "second"});

    // Named, and signed by it.
    CHECK(keys.is_signed_by(bare_token(first.key.get(), "first")));
    CHECK(keys.is_signed_by(bare_token(second.key.get(), "second")));
    // Names one key in the set, signed by another: only the named key is tried.
    CHECK_FALSE(keys.is_signed_by(bare_token(first.key.get(), "second")));
    // Names no key, or one not in the set: every RS256 key is tried.
    CHECK(keys.is_signed_by(bare_token(second.key.get(), std::nullopt)));
    CHECK(keys.is_signed_by(bare_token(second.key.get(), "not-in-the-set")));
    // Signed by a key that is not in the set, however it is named.
    CHECK_FALSE(keys.is_signed_by(bare_token(outsider.key.get(), std::nullopt)));
    CHECK_FALSE(keys.is_signed_by(bare_token(outsider.key.get(), "first")));
    CHECK_FALSE(keys.is_signed_by(bare_token(outsider.key.get(), "not-in-the-set")));
}

TEST_CASE("a key set alone validates a license, whichever key it names")
{
    const auto key = tests::generate_key();
    const auto validator = make_validator(
        options_with("", key_set_of({tests::rsa_public_jwk(key.key.get(), "account-key")}).dump()));

    for (const std::optional<std::string>& kid : {std::optional<std::string>("account-key"),
                                                  std::optional<std::string>(),
                                                  std::optional<std::string>("a-newer-key")}) {
        CAPTURE(kid.value_or("(none)"));
        const auto token = tests::make_token(key.key.get(), tests::default_claims(), rs256_header(kid));
        const auto result = validator->validate_token(token);
        CHECK(result.id == "license-123");
    }
}

TEST_CASE("with only a PEM, a token naming a key it doesn't know is checked against the PEM")
{
    const auto key = tests::generate_key();
    const auto other = tests::generate_key();
    const auto validator = make_validator(options_with(key.public_pem, std::nullopt));

    CHECK(validator->signing_key_ids().empty());

    const auto token = tests::make_token(key.key.get(), tests::default_claims(), rs256_header("a-newer-key"));
    CHECK(validator->validate_token(token).id == "license-123");

    const auto forged = tests::make_token(other.key.get(), tests::default_claims(), rs256_header("a-newer-key"));
    CHECK(rejection(*validator, forged) == "License token signature is not valid");
}

TEST_CASE("a PEM beside a key set")
{
    const auto pem_key = tests::generate_key();
    const auto set_key = tests::generate_key();
    const signing_key_set keys(pem_key.public_pem, key_set_of({tests::rsa_public_jwk(set_key.key.get(), "set-key")}).dump());

    CHECK(keys.key_ids() == std::vector<std::string>{"set-key"});
    CHECK(keys.is_signed_by(bare_token(set_key.key.get(), "set-key")));
    CHECK(keys.is_signed_by(bare_token(set_key.key.get(), std::nullopt)));
    CHECK(keys.is_signed_by(bare_token(pem_key.key.get(), std::nullopt)));
    CHECK(keys.is_signed_by(bare_token(pem_key.key.get(), "unknown")));
    // Naming the set's key means the PEM's is not tried.
    CHECK_FALSE(keys.is_signed_by(bare_token(pem_key.key.get(), "set-key")));
}

TEST_CASE("reading a key set")
{
    const auto key = tests::generate_key();
    const auto rsa = tests::rsa_public_jwk(key.key.get(), "rsa-key");

    SUBCASE("a single JWK, not wrapped in a set")
    {
        const signing_key_set keys("", rsa.dump());
        CHECK(keys.key_ids() == std::vector<std::string>{"rsa-key"});
        CHECK(keys.is_signed_by(bare_token(key.key.get(), "rsa-key")));
    }

    SUBCASE("an RSA key with no alg is for RS256")
    {
        auto without_alg = rsa;
        without_alg.erase("alg");
        const signing_key_set keys("", key_set_of({without_alg}).dump());
        CHECK(keys.is_signed_by(bare_token(key.key.get(), "rsa-key")));
    }

    SUBCASE("a key that is not for signatures is left out")
    {
        auto encryption = rsa;
        encryption["use"] = "enc";
        encryption["kid"] = "encryption-key";
        const signing_key_set keys("", key_set_of({encryption, rsa}).dump());
        CHECK(keys.key_ids() == std::vector<std::string>{"rsa-key"});
        CHECK_THROWS_AS(signing_key_set("", key_set_of({encryption}).dump()), configuration_error);
    }

    SUBCASE("keys this version can't verify with are left out")
    {
        const auto unsupported = key_set_of({
            vector_key("unsupported-ml-dsa-44"),
            vector_key("unsupported-ed25519"),
            {{"kty", "RSA"}, {"alg", "PS256"}, {"kid", "pss"}, {"n", rsa.at("n")}, {"e", rsa.at("e")}},
            {{"kty", "RSA"}, {"kid", "no-modulus"}, {"e", rsa.at("e")}},
            {{"kty", "RSA"}, {"kid", "bad-modulus"}, {"n", "!!"}, {"e", rsa.at("e")}},
            "not a key",
        });

        CHECK_THROWS_WITH_AS(signing_key_set("", unsupported.dump()),
                             "The key set has no key this version of moonbase-cpp can verify with",
                             configuration_error);

        // With a PEM there is still a key, and the set adds none.
        const signing_key_set keys(key.public_pem, unsupported.dump());
        CHECK(keys.key_ids().empty());
        CHECK(keys.is_signed_by(bare_token(key.key.get(), "unsupported-ml-dsa-44")));
    }

    SUBCASE("an ML-DSA-44-ES256 key that is not one is left out")
    {
        check_malformed_composite_keys_are_left_out(mldsa44_es256_case(), rsa);
    }

    SUBCASE("an ML-DSA-65-ES384 key that is not one is left out")
    {
        check_malformed_composite_keys_are_left_out(mldsa65_es384_case(), rsa);
    }

    SUBCASE("a composite key under the other composite's alg is left out")
    {
        // Each composite's pub is a different length, so neither reads as the other.
        auto mismatched = vector_key_for("ML-DSA-65-ES384");
        mismatched["alg"] = "ML-DSA-44-ES256";
        mismatched["kid"] = "mismatched";
        const signing_key_set keys("", key_set_of({mismatched, rsa}).dump());
        CHECK(keys.key_ids() == std::vector<std::string>{"rsa-key"});
    }

    SUBCASE("each kid is listed once")
    {
        const signing_key_set keys("", key_set_of({rsa, rsa}).dump());
        CHECK(keys.key_ids() == std::vector<std::string>{"rsa-key"});
    }

    SUBCASE("text that is not a key set")
    {
        CHECK_THROWS_WITH_AS(signing_key_set("", "{\"keys\": ["), "The key set is not valid JSON", configuration_error);
        for (const auto* text : {"[]", "{}", "{\"keys\": {}}", "\"keys\"", "42"}) {
            CAPTURE(text);
            CHECK_THROWS_AS(signing_key_set("", text), configuration_error);
        }
    }

    SUBCASE("neither a PEM nor a key set")
    {
        CHECK_THROWS_WITH_AS(signing_key_set("", std::nullopt), "A public key or a key set must be given",
                             configuration_error);
        CHECK_THROWS_WITH_AS(signing_key_set(" \n", std::string(" \t")), "A public key or a key set must be given",
                             configuration_error);
    }
}

TEST_CASE("licensing needs a public key or a key set")
{
    const auto key = tests::generate_key();
    const auto transport = std::make_shared<tests::recording_transport>();
    const auto device_ids = std::make_shared<static_device_id_resolver>("device-name", "device-id");

    CHECK_THROWS_WITH_AS(licensing(options_with("", std::nullopt), nullptr, device_ids, transport),
                         "Moonbase public_key or key_set is required", configuration_error);
    CHECK_THROWS_WITH_AS(licensing(options_with("  ", std::string("\n")), nullptr, device_ids, transport),
                         "Moonbase public_key or key_set is required", configuration_error);
    CHECK_NOTHROW(licensing(options_with("", vector_key_set()), nullptr, device_ids, transport));
    CHECK_NOTHROW(licensing(options_with(key.public_pem, std::nullopt), nullptr, device_ids, transport));
    CHECK_THROWS_AS(licensing(options_with("", std::string("not json")), nullptr, device_ids, transport),
                    configuration_error);
}

TEST_CASE("an ECDSA signature must be strict DER")
{
    SUBCASE("minimal DER reads, and writes back the same")
    {
        const auto der = bytes({0x30, 0x07, 0x02, 0x02, 0x00, 0x80, 0x02, 0x01, 0x01});
        const auto fixed = to_fixed(der);
        REQUIRE(fixed.has_value());
        CHECK((*fixed)[31] == 0x80);
        CHECK((*fixed)[63] == 0x01);
        CHECK(std::count((*fixed).begin(), (*fixed).end(), 0) == 62);
        CHECK(detail::crypto::der::encode_ecdsa_signature(*fixed) == der);
    }

    SUBCASE("a 32-byte integer with its high bit set takes a leading zero")
    {
        std::vector<unsigned char> der = {0x30, 0x26, 0x02, 0x21, 0x00};
        for (int i = 0; i < 32; ++i) {
            der.push_back(0xff);
        }
        der.insert(der.end(), {0x02, 0x01, 0x01});
        const auto fixed = to_fixed(der);
        REQUIRE(fixed.has_value());
        CHECK((*fixed)[0] == 0xff);
        CHECK(detail::crypto::der::encode_ecdsa_signature(*fixed) == der);
    }

    SUBCASE("anything else is refused")
    {
        const std::vector<std::pair<const char*, std::vector<unsigned char>>> refused = {
            {"empty", {}},
            {"not a sequence", bytes({0x31, 0x06, 0x02, 0x01, 0x01, 0x02, 0x01, 0x01})},
            {"a length in long form it doesn't need", bytes({0x30, 0x81, 0x06, 0x02, 0x01, 0x01, 0x02, 0x01, 0x01})},
            {"a sequence length that is off", bytes({0x30, 0x07, 0x02, 0x01, 0x01, 0x02, 0x01, 0x01})},
            {"a byte after the sequence", bytes({0x30, 0x06, 0x02, 0x01, 0x01, 0x02, 0x01, 0x01, 0x00})},
            {"a needless leading zero", bytes({0x30, 0x07, 0x02, 0x02, 0x00, 0x01, 0x02, 0x01, 0x01})},
            {"a negative integer", bytes({0x30, 0x06, 0x02, 0x01, 0x80, 0x02, 0x01, 0x01})},
            {"an empty integer", bytes({0x30, 0x05, 0x02, 0x00, 0x02, 0x01, 0x01})},
            {"one integer", bytes({0x30, 0x03, 0x02, 0x01, 0x01})},
            {"not an integer", bytes({0x30, 0x06, 0x04, 0x01, 0x01, 0x02, 0x01, 0x01})},
        };
        for (const auto& entry : refused) {
            CAPTURE(entry.first);
            CHECK_FALSE(to_fixed(entry.second).has_value());
        }

        // An integer over 32 bytes.
        std::vector<unsigned char> too_long = {0x30, 0x26, 0x02, 0x21, 0x01};
        for (int i = 0; i < 32; ++i) {
            too_long.push_back(0x01);
        }
        too_long.insert(too_long.end(), {0x02, 0x01, 0x01});
        CHECK_FALSE(to_fixed(too_long).has_value());
    }

    SUBCASE("on P-384, integers up to 48 bytes")
    {
        const auto short_form = bytes({0x30, 0x07, 0x02, 0x02, 0x00, 0x80, 0x02, 0x01, 0x01});
        const auto fixed_small = to_fixed(short_form, ecdsa_curve::p384);
        REQUIRE(fixed_small.has_value());
        REQUIRE(fixed_small->size() == 96);
        CHECK((*fixed_small)[47] == 0x80);
        CHECK((*fixed_small)[95] == 0x01);
        CHECK(detail::crypto::der::encode_ecdsa_signature(*fixed_small) == short_form);

        // 48 bytes with the high bit set, and so a leading zero: too wide for
        // P-256, as wide as P-384 takes.
        std::vector<unsigned char> widest = {0x30, 0x66, 0x02, 0x31, 0x00};
        widest.insert(widest.end(), 48, 0xff);
        widest.insert(widest.end(), {0x02, 0x31, 0x00});
        widest.insert(widest.end(), 48, 0xfe);
        REQUIRE(widest.size() == 104);
        CHECK_FALSE(to_fixed(widest).has_value());
        const auto fixed_widest = to_fixed(widest, ecdsa_curve::p384);
        REQUIRE(fixed_widest.has_value());
        CHECK((*fixed_widest)[0] == 0xff);
        CHECK((*fixed_widest)[48] == 0xfe);
        CHECK(detail::crypto::der::encode_ecdsa_signature(*fixed_widest) == widest);

        // An integer over 48 bytes.
        std::vector<unsigned char> too_long = {0x30, 0x36, 0x02, 0x31, 0x01};
        too_long.insert(too_long.end(), 48, 0x01);
        too_long.insert(too_long.end(), {0x02, 0x01, 0x01});
        CHECK_FALSE(to_fixed(too_long, ecdsa_curve::p384).has_value());
    }
}

TEST_CASE("x-mb-signing-keys tells Moonbase which keys the app can verify")
{
    const auto key = tests::generate_key();
    const auto device_ids = std::make_shared<static_device_id_resolver>("device-name", "device-id");

    // One of each request: an activation request, its poll, a validation, a
    // revocation and a moonbase_JUCEClient license's conversion.
    const auto requests_with = [&](const licensing_options& options) {
        auto transport = std::make_shared<tests::recording_transport>(std::deque<http_response>{
            http_response{200, {}, R"({"id":"request-123","request":"https://demo.moonbase.sh/api/client/activations/request-123?format=JWT","browser":"https://demo.moonbase.sh/activate?token=request-123"})"},
            http_response{204, {}, ""},
            http_response{400, {}, R"({"title":"Invalid","detail":"Token is not valid"})"},
            http_response{200, {}, ""},
            http_response{400, {}, R"({"title":"Invalid","detail":"License is not valid"})"},
        });
        license_client client(options, device_ids, make_validator(options), transport);
        const auto request = client.request_activation();
        CHECK_FALSE(client.get_requested_activation(request).has_value());
        CHECK_THROWS_AS((void)client.validate_token_online("a.b.c"), license_invalid_error);
        client.revoke_activation("a.b.c");
        CHECK_THROWS_AS((void)client.convert_legacy_license("legacy"), license_invalid_error);
        REQUIRE(transport->requests.size() == 5);
        return transport->requests;
    };

    SUBCASE("with a key set, every key it can verify with")
    {
        // RS256, ML-DSA-44-ES256 and ML-DSA-65-ES384, in the set's order.
        const auto expected = vectors().at("supportedKeyIds").get<std::vector<std::string>>();
        REQUIRE(expected.size() == 3);
        for (const auto& request : requests_with(options_with("", vector_key_set()))) {
            CAPTURE(request.url);
            REQUIRE(request.headers.count("x-mb-signing-keys") == 1);
            CHECK(request.headers.at("x-mb-signing-keys") == expected[0] + "," + expected[1] + "," + expected[2]);
        }
    }

    SUBCASE("each kid once, and a PEM beside it changes nothing")
    {
        const auto rsa = tests::rsa_public_jwk(key.key.get(), "rsa-key");
        const auto set = key_set_of({rsa, rsa, tests::rsa_public_jwk(key.key.get(), "rotated-key")}).dump();
        for (const auto& request : requests_with(options_with(key.public_pem, set))) {
            CAPTURE(request.url);
            CHECK(request.headers.at("x-mb-signing-keys") == "rsa-key,rotated-key");
        }
    }

    SUBCASE("a kid the header can't carry is left out of it")
    {
        const auto set = key_set_of({tests::rsa_public_jwk(key.key.get(), "two,keys"),
                                     tests::rsa_public_jwk(key.key.get(), "line\r\nbreak"),
                                     tests::rsa_public_jwk(key.key.get(), "with space"),
                                     tests::rsa_public_jwk(key.key.get(), "account-key")}).dump();
        for (const auto& request : requests_with(options_with("", set))) {
            CAPTURE(request.url);
            CHECK(request.headers.at("x-mb-signing-keys") == "account-key");
        }
    }

    SUBCASE("with only a PEM, none")
    {
        for (const auto& request : requests_with(options_with(key.public_pem, std::nullopt))) {
            CAPTURE(request.url);
            CHECK(request.headers.count("x-mb-signing-keys") == 0);
        }
    }

    SUBCASE("with a key set whose keys have no kid, none")
    {
        auto anonymous = tests::rsa_public_jwk(key.key.get(), std::nullopt);
        for (const auto& request : requests_with(options_with("", key_set_of({anonymous}).dump()))) {
            CAPTURE(request.url);
            CHECK(request.headers.count("x-mb-signing-keys") == 0);
        }
    }
}

//==============================================================================
// A license signed with a key the app doesn't hold, swapped with Moonbase.
//==============================================================================

namespace {

struct app_without_the_signing_key {
    tests::generated_key held = tests::generate_key();    // the one key in the app's set
    tests::generated_key outside = tests::generate_key(); // signed the license on the device
    std::shared_ptr<tests::recording_transport> transport = std::make_shared<tests::recording_transport>();
    std::shared_ptr<memory_license_store> store = std::make_shared<memory_license_store>();
    licensing instance;

    app_without_the_signing_key()
        : instance(options(), store, std::make_shared<static_device_id_resolver>("device-name", "device-id"), transport)
    {
    }

    licensing_options options() const
    {
        auto result = options_with("", key_set_of({tests::rsa_public_jwk(held.key.get(), "held-key")}).dump());
        result.account_id = "tenant-1";
        return result;
    }

    // As Moonbase signed licenses before the app left the key out: RS256, naming no key.
    std::string stored(nlohmann::json claims = tests::default_claims()) const
    {
        return tests::make_token(outside.key.get(), std::move(claims));
    }

    // Moonbase's answer, signed with the key the app holds.
    std::string answer(nlohmann::json claims = tests::default_claims()) const
    {
        claims["validated"] = tests::now_seconds();
        return tests::make_token(held.key.get(), std::move(claims), rs256_header("held-key"));
    }
};

} // namespace

TEST_CASE("only a signature the keys can't check, on a license for this product and account, is worth asking about")
{
    app_without_the_signing_key app;
    const auto& validator = app.instance.validator();

    CHECK_THROWS_AS((void)validator.validate_token(app.stored()), license_signature_error);
    // The message every SDK and the signature vectors use.
    CHECK_THROWS_WITH((void)validator.validate_token(app.stored()), "License token signature is not valid");
    CHECK(validator.validate_token(app.answer()).id == "license-123");

    // Refused here, as any invalid license: nothing Moonbase could make good.
    const auto refused_here = [&](const std::string& token) {
        try {
            (void)validator.validate_token(token);
        } catch (const license_signature_error&) {
            return false;
        } catch (const license_invalid_error&) {
            return true;
        }
        return false;
    };
    const auto header = tests::base64url_json(rs256_header(std::nullopt));
    const auto not_json = detail::base64url_encode(reinterpret_cast<const unsigned char*>("not json"), 8);
    const auto unsigned_input = header + "." + not_json;
    const auto signature = tests::sign_rs256(app.outside.key.get(), unsigned_input);

    CHECK(refused_here("not-a-token"));
    CHECK(refused_here(tests::make_token(app.outside.key.get(), tests::default_claims(), {{"alg", "HS256"}, {"typ", "JWT"}})));
    CHECK(refused_here(app.stored(tests::default_claims("device-id", "another-product"))));
    CHECK(refused_here(app.stored(tests::default_claims("device-id", "demo-app", "another-account"))));
    CHECK(refused_here(unsigned_input + "." + detail::base64url_encode(signature.data(), signature.size())));
}

TEST_CASE("a license signed with a key the app doesn't hold is swapped with Moonbase, however recently it says it was checked")
{
    app_without_the_signing_key app;
    const auto stored = app.stored(); // validated 30 seconds ago, by its own word
    const auto answer = app.answer();
    app.transport->responses.push_back(http_response{200, {}, answer});

    const auto license = app.instance.validate_token_online(stored);

    REQUIRE(app.transport->requests.size() == 1);
    const auto& request = app.transport->requests.front();
    CHECK(request.method == "POST");
    CHECK(request.url.find("/api/client/licenses/demo-app/validate") != std::string::npos);
    CHECK(request.body == stored);
    CHECK(request.headers.at("x-mb-signing-keys") == "held-key");
    CHECK(license.token == answer);
    REQUIRE(app.store->load_local_license().has_value());
    CHECK(app.store->load_local_license()->token == answer);
}

TEST_CASE("a license signed with a key the app doesn't hold is swapped when it claims to be offline too")
{
    app_without_the_signing_key app;
    auto claims = tests::default_claims();
    claims["method"] = "Offline";
    const auto answer = app.answer(claims);
    app.transport->responses.push_back(http_response{200, {}, answer});

    const auto license = app.instance.validate_token_online(app.stored(claims));

    CHECK(app.transport->requests.size() == 1);
    CHECK(license.token == answer);
    CHECK(license.method == activation_method::offline);
}

TEST_CASE("a license signed with a key the app doesn't hold is refused when Moonbase refuses it")
{
    app_without_the_signing_key app; // forged, or another account's
    app.transport->responses.push_back(http_response{
        400, {}, R"({"status":400,"title":"Invalid license","detail":"License is not valid","errorType":"LicenseInvalid"})"});

    CHECK_THROWS_WITH_AS((void)app.instance.validate_token_online(app.stored()), "License is not valid",
                         license_invalid_error);
    CHECK(app.transport->requests.size() == 1);
    CHECK_FALSE(app.store->load_local_license().has_value());
}

TEST_CASE("a license signed with a key the app doesn't hold is refused after one request when the answer still can't be checked")
{
    app_without_the_signing_key app; // the account has no key the app holds to sign with
    app.transport->responses.push_back(http_response{200, {}, app.stored()});
    app.transport->responses.push_back(http_response{200, {}, app.answer()}); // never asked for

    CHECK_THROWS_AS((void)app.instance.validate_token_online(app.stored()), license_invalid_error);
    CHECK(app.transport->requests.size() == 1);
    CHECK_FALSE(app.store->load_local_license().has_value());
}

TEST_CASE("a license signed with a key the app doesn't hold lets a network failure through, with no grace period")
{
    app_without_the_signing_key app; // no answer queued: the transport fails, as offline

    bool network_failure = false;
    try {
        (void)app.instance.validate_token_online(app.stored());
    } catch (const moonbase_error&) {
    } catch (const std::runtime_error&) {
        network_failure = true;
    }
    CHECK(network_failure);
    CHECK(app.transport->requests.size() == 1);
}

TEST_CASE("Moonbase's answer to a license signed with a key the app doesn't hold is stored as any answer is")
{
    SUBCASE("revoked")
    {
        app_without_the_signing_key app;
        app.transport->responses.push_back(http_response{
            400, {}, R"({"status":400,"title":"Invalid state","detail":"License has been revoked","errorType":"LicenseRevoked"})"});
        CHECK_THROWS_AS((void)app.instance.validate_token_online(app.stored()), license_revoked_error);
    }

    SUBCASE("not stored when should_persist says not to")
    {
        app_without_the_signing_key app;
        const auto answer = app.answer();
        app.transport->responses.push_back(http_response{200, {}, answer});
        CHECK(app.instance.validate_token_online(app.stored(), [] { return false; }).token == answer);
        CHECK_FALSE(app.store->load_local_license().has_value());
    }
}

TEST_CASE("a token the app refuses for anything but its signature is never sent to Moonbase")
{
    app_without_the_signing_key app;
    // A signature of a length no base64url encoding has.
    const auto stored = app.stored();
    const auto signature_length = stored.size() - stored.rfind('.') - 1;
    const auto bad_length = stored + std::string((5 - signature_length % 4) % 4, 'A');
    REQUIRE((bad_length.size() - bad_length.rfind('.') - 1) % 4 == 1);

    const std::vector<std::string> tokens{
        "not-a-token",
        bad_length,
        tests::make_token(app.outside.key.get(), tests::default_claims(), {{"alg", "HS256"}, {"typ", "JWT"}}),
        app.stored(tests::default_claims("device-id", "another-product")),
        app.stored(tests::default_claims("device-id", "demo-app", "another-account")),
    };
    for (const auto& token : tokens) {
        CAPTURE(token);
        CHECK_THROWS_AS((void)app.instance.validate_token_online(token), license_invalid_error);
    }
    CHECK(app.transport->requests.empty());
}
