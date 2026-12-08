#pragma once

// Minimal DER/TLV reader, just enough to normalize an RSA public key into
// PKCS#1 `RSAPublicKey` form and (for the Windows CNG backend) split it into
// its modulus and exponent, plus the few encoders and the ECDSA signature
// reader the key set needs (see the end of this file). Accepted inputs: PEM SPKI
// (`-----BEGIN PUBLIC KEY-----`), PEM PKCS#1 (`-----BEGIN RSA PUBLIC KEY-----`),
// and raw base64 of either DER encoding.
//
// Every backend turns the key text into DER with decode_key_bytes, so a key
// string that works on one platform works on all of them. The OpenSSL backend
// then hands the DER to OpenSSL; the Apple and Windows backends normalize it
// with the reader below.

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "moonbase/detail/base64.hpp"
#include "moonbase/errors.hpp"

namespace moonbase::detail::crypto::der {

struct cursor {
    const unsigned char* p;
    const unsigned char* end;
};

struct tlv {
    unsigned char tag;
    const unsigned char* content;
    std::size_t length;
};

inline unsigned char read_byte(cursor& c)
{
    if (c.p >= c.end) {
        throw license_invalid_error("Public key is not a supported RSA public key");
    }
    return *c.p++;
}

// Definite-length encoding, short and long form. RSA-2048 keys push the inner
// structures past 127 bytes, so long-form (0x82 hi lo) is the common case, not
// a corner case — handle it or real keys mis-parse.
inline std::size_t read_length(cursor& c)
{
    const unsigned char first = read_byte(c);
    if ((first & 0x80U) == 0) {
        return first;
    }
    const unsigned count = first & 0x7FU;
    if (count == 0 || count > sizeof(std::size_t)) {
        throw license_invalid_error("Public key is not a supported RSA public key");
    }
    std::size_t length = 0;
    for (unsigned i = 0; i < count; ++i) {
        length = (length << 8U) | read_byte(c);
    }
    return length;
}

inline tlv read_tlv(cursor& c)
{
    const unsigned char tag = read_byte(c);
    const std::size_t length = read_length(c);
    // Bounds-check before advancing: a short- or long-form length larger than
    // the bytes that remain is a malformed key, not a licence to read past the
    // decoded buffer.
    if (static_cast<std::size_t>(c.end - c.p) < length) {
        throw license_invalid_error("Public key is not a supported RSA public key");
    }
    const unsigned char* content = c.p;
    c.p += length;
    return tlv{tag, content, length};
}

// Strip the PEM armor (if any) and base64-decode to raw DER bytes. The armor is
// found by its markers rather than by line, so a key that lost its line breaks
// on the way (an XML attribute, a JSON string, an environment variable) or
// picked up indentation still decodes. base64_decode skips the whitespace left
// inside the body.
inline std::vector<unsigned char> decode_key_bytes(const std::string& key_material)
{
    constexpr std::string_view begin_marker = "-----BEGIN";
    constexpr std::string_view end_marker = "-----END";
    constexpr std::string_view dashes = "-----";

    const auto begin = key_material.find(begin_marker);
    if (begin == std::string::npos) {
        return base64_decode(key_material);
    }

    // The label ("PUBLIC KEY", "RSA PUBLIC KEY") runs up to the next five dashes.
    const auto label_end = key_material.find(dashes, begin + begin_marker.size());
    if (label_end == std::string::npos) {
        return {};
    }

    const auto body_begin = label_end + dashes.size();
    const auto body_end = key_material.find(end_marker, body_begin);
    const std::string_view body = std::string_view(key_material).substr(
        body_begin, body_end == std::string::npos ? std::string_view::npos : body_end - body_begin);
    return base64_decode(body);
}

// Normalize any accepted key shape to PKCS#1 `RSAPublicKey` DER
// (`SEQUENCE { INTEGER n, INTEGER e }`).
inline std::vector<unsigned char> normalize_to_pkcs1(const std::string& key_material)
{
    std::vector<unsigned char> der = decode_key_bytes(key_material);
    if (der.empty()) {
        throw license_invalid_error("Public key is not a supported RSA public key");
    }

    const unsigned char* begin = der.data();
    cursor top{der.data(), der.data() + der.size()};
    const tlv outer = read_tlv(top);
    if (outer.tag != 0x30) {
        throw license_invalid_error("Public key is not a supported RSA public key");
    }
    const std::size_t outer_total = static_cast<std::size_t>(top.p - begin);

    // Peek the first element inside the outer SEQUENCE to discriminate.
    cursor inner{outer.content, outer.content + outer.length};
    cursor peek = inner;
    const tlv first = read_tlv(peek);

    if (first.tag == 0x02) {
        // INTEGER first => already PKCS#1 RSAPublicKey. Return the outer TLV.
        return std::vector<unsigned char>(der.begin(),
                                          der.begin() + static_cast<std::ptrdiff_t>(outer_total));
    }

    if (first.tag == 0x30) {
        // SEQUENCE first => SPKI: SEQUENCE { AlgorithmIdentifier, BIT STRING }.
        read_tlv(inner); // skip AlgorithmIdentifier
        const tlv bitstring = read_tlv(inner);
        if (bitstring.tag != 0x03 || bitstring.length < 1) {
            throw license_invalid_error("Public key is not a supported RSA public key");
        }
        // First content byte of a BIT STRING is the unused-bit count (0 here);
        // the remainder is the embedded PKCS#1 RSAPublicKey DER.
        const unsigned char* pk = bitstring.content + 1;
        const std::size_t pk_len = bitstring.length - 1;
        return std::vector<unsigned char>(pk, pk + pk_len);
    }

    throw license_invalid_error("Public key is not a supported RSA public key");
}

struct rsa_components {
    std::vector<unsigned char> modulus;  // big-endian, sign byte stripped
    std::vector<unsigned char> exponent; // big-endian, sign byte stripped
};

// Split PKCS#1 `SEQUENCE { INTEGER n, INTEGER e }` into raw big-endian (n, e),
// stripping the leading 0x00 sign byte DER prepends when the high bit is set.
inline rsa_components parse_rsa_pkcs1(const std::vector<unsigned char>& pkcs1)
{
    cursor top{pkcs1.data(), pkcs1.data() + pkcs1.size()};
    const tlv seq = read_tlv(top);
    if (seq.tag != 0x30) {
        throw license_invalid_error("Public key is not a supported RSA public key");
    }
    cursor in{seq.content, seq.content + seq.length};
    const tlv modulus = read_tlv(in);
    const tlv exponent = read_tlv(in);
    if (modulus.tag != 0x02 || exponent.tag != 0x02) {
        throw license_invalid_error("Public key is not a supported RSA public key");
    }

    const auto strip = [](const unsigned char* p, std::size_t len) {
        while (len > 1 && p[0] == 0x00) {
            ++p;
            --len;
        }
        return std::vector<unsigned char>(p, p + len);
    };

    return rsa_components{strip(modulus.content, modulus.length),
                          strip(exponent.content, exponent.length)};
}

// The tag-length header of a DER element, in the minimal form.
inline void append_header(std::vector<unsigned char>& out, unsigned char tag, std::size_t length)
{
    out.push_back(tag);
    if (length < 0x80U) {
        out.push_back(static_cast<unsigned char>(length));
        return;
    }
    unsigned char bytes[sizeof(std::size_t)]{};
    std::size_t count = 0;
    for (std::size_t rest = length; rest != 0; rest >>= 8U) {
        bytes[count++] = static_cast<unsigned char>(rest & 0xFFU);
    }
    out.push_back(static_cast<unsigned char>(0x80U | count));
    while (count != 0) {
        out.push_back(bytes[--count]);
    }
}

// A non-negative big-endian integer as a DER INTEGER: leading zero bytes
// dropped, and one 0x00 put back when the high bit would make it negative.
inline void append_unsigned_integer(std::vector<unsigned char>& out, const unsigned char* bytes,
                                    std::size_t length)
{
    while (length > 1 && bytes[0] == 0x00) {
        ++bytes;
        --length;
    }
    const bool pad = length == 0 || (bytes[0] & 0x80U) != 0;
    append_header(out, 0x02, length + (pad ? 1U : 0U));
    if (pad) {
        out.push_back(0x00);
    }
    out.insert(out.end(), bytes, bytes + length);
}

// PKCS#1 `RSAPublicKey` DER from a modulus and exponent as big-endian bytes, as
// a JWK carries them in `n` and `e`.
inline std::vector<unsigned char> encode_rsa_pkcs1(const std::vector<unsigned char>& modulus,
                                                   const std::vector<unsigned char>& exponent)
{
    std::vector<unsigned char> integers;
    append_unsigned_integer(integers, modulus.data(), modulus.size());
    append_unsigned_integer(integers, exponent.data(), exponent.size());

    std::vector<unsigned char> out;
    append_header(out, 0x30, integers.size());
    out.insert(out.end(), integers.begin(), integers.end());
    return out;
}

// The curves an ECDSA half of a composite signature is on. Each comes with its
// own hash, as ES256 and ES384 pair them: SHA-256 for P-256, SHA-384 for P-384.
enum class ecdsa_curve { p256, p384 };

// The size in bytes of a coordinate on the curve, and so of r and of s.
constexpr std::size_t ecdsa_coordinate_length(ecdsa_curve curve) noexcept
{
    return curve == ecdsa_curve::p256 ? 32 : 48;
}

// The size in bytes of the uncompressed point 0x04 || X || Y.
constexpr std::size_t ecdsa_point_length(ecdsa_curve curve) noexcept
{
    return 1 + 2 * ecdsa_coordinate_length(curve);
}

// A DER `Ecdsa-Sig-Value` (SEQUENCE { INTEGER r, INTEGER s }) as r || s, each
// as wide as a coordinate on the curve: the form CNG verifies, and the one every
// Moonbase SDK reads the signature into. Empty for anything but the exact,
// minimal encoding: no trailing bytes, no needless leading zeros, no negative
// integers, nothing wider than a coordinate. Every Moonbase SDK reads the ECDSA
// half of a composite signature this strictly, so they accept and refuse the
// same tokens.
inline std::optional<std::vector<unsigned char>> ecdsa_signature_to_fixed(const unsigned char* der,
                                                                          std::size_t length,
                                                                          ecdsa_curve curve)
{
    const std::size_t coordinate = ecdsa_coordinate_length(curve);
    // Two integers of up to coordinate + 1 bytes keep the length in short form.
    if (length < 8 || length > 2 + 2 * (2 + coordinate + 1) || der[0] != 0x30 || der[1] != length - 2) {
        return std::nullopt;
    }

    std::vector<unsigned char> result(2 * coordinate);
    std::size_t position = 2;
    for (std::size_t integer = 0; integer < 2; ++integer) {
        if (position + 2 > length || der[position] != 0x02) {
            return std::nullopt;
        }
        std::size_t size = der[position + 1];
        std::size_t start = position + 2;
        if (size < 1 || size > coordinate + 1 || start + size > length
            || (der[start] & 0x80U) != 0
            || (size > 1 && der[start] == 0 && (der[start + 1] & 0x80U) == 0)) {
            return std::nullopt;
        }

        position = start + size;
        if (der[start] == 0 && size > 1) {
            ++start;
            --size;
        }
        if (size > coordinate) {
            return std::nullopt;
        }
        std::copy(der + start, der + start + size,
                  result.begin() + static_cast<std::ptrdiff_t>(integer * coordinate + coordinate - size));
    }
    if (position != length) {
        return std::nullopt;
    }
    return result;
}

// r || s back as the minimal DER `Ecdsa-Sig-Value`, which is what
// Security.framework and OpenSSL verify. r and s are each half of signature.
inline std::vector<unsigned char> encode_ecdsa_signature(const std::vector<unsigned char>& signature)
{
    const std::size_t half = signature.size() / 2;
    std::vector<unsigned char> integers;
    append_unsigned_integer(integers, signature.data(), half);
    append_unsigned_integer(integers, signature.data() + half, half);

    std::vector<unsigned char> out;
    append_header(out, 0x30, integers.size());
    out.insert(out.end(), integers.begin(), integers.end());
    return out;
}

} // namespace moonbase::detail::crypto::der
