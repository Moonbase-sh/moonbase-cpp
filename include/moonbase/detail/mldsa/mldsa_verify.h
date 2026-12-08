/*
 * ML-DSA-44 and ML-DSA-65 signature verification, from the bundled
 * mldsa-native (see README.md beside this file).
 *
 * Declared for C and C++ alike. The definitions are in mldsa_verify.c, which
 * is C and has to be compiled as C: the moonbase_cpp CMake target builds it for
 * you (as the moonbase_mldsa library), and the moonbase_licensing JUCE module
 * through moonbase_licensing_mldsa.c. A build that uses neither compiles that
 * one file.
 */
#ifndef MOONBASE_MLDSA_VERIFY_H
#define MOONBASE_MLDSA_VERIFY_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Whether `signature` is an ML-DSA-44 (FIPS 204) signature of `message` under
 * `public_key`, with `context` as the context string. Returns 0 when it is, and
 * -1 when it is not, including for a signature or public key of the wrong
 * length (2,420 and 1,312 bytes) and a context longer than 255 bytes.
 */
int moonbase_mldsa44_verify(const unsigned char* signature, size_t signature_length,
                            const unsigned char* message, size_t message_length,
                            const unsigned char* context, size_t context_length,
                            const unsigned char* public_key, size_t public_key_length);

/*
 * The same for ML-DSA-65, whose signatures are 3,309 bytes and public keys
 * 1,952 bytes.
 */
int moonbase_mldsa65_verify(const unsigned char* signature, size_t signature_length,
                            const unsigned char* message, size_t message_length,
                            const unsigned char* context, size_t context_length,
                            const unsigned char* public_key, size_t public_key_length);

#ifdef __cplusplus
}
#endif

#endif /* MOONBASE_MLDSA_VERIFY_H */
