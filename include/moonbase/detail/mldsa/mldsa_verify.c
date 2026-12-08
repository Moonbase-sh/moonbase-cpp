/*
 * The bundled ML-DSA verifier: mldsa-native (see README.md beside this file),
 * built as one compilation unit with mldsa_config.h, behind the functions
 * mldsa_verify.h declares.
 *
 * This file is C and has to be compiled as C. The moonbase_cpp CMake target
 * builds it as the moonbase_mldsa library and the moonbase_licensing JUCE module
 * through moonbase_licensing_mldsa.c; a build that uses neither compiles this
 * file itself. It needs no include path of its own.
 */

#include "mldsa_verify.h"

/*
 * mldsa-native includes its configuration from mldsa-native/src/common.h, so
 * this path is relative to that folder.
 */
#define MLD_CONFIG_FILE "../../mldsa_config.h"

/*
 * With every function static, the parts of mldsa-native's verification API
 * this file doesn't call are unused, which compilers warn about.
 */
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4505) /* unreferenced function with internal linkage has been removed */
#endif

/*
 * mldsa-native once per parameter set, as upstream's multi-level build does
 * it: the first copy brings the code every parameter set shares (Keccak, for
 * one), and the second leaves it out.
 */
#define MLD_CONFIG_MULTILEVEL_WITH_SHARED
#define MLD_CONFIG_MONOBUILD_KEEP_SHARED_HEADERS
#define MLD_CONFIG_PARAMETER_SET 44
#include "mldsa-native/mldsa_native.c"
#undef MLD_CONFIG_PARAMETER_SET
#undef MLD_CONFIG_MULTILEVEL_WITH_SHARED

#define MLD_CONFIG_MULTILEVEL_NO_SHARED
#undef MLD_CONFIG_MONOBUILD_KEEP_SHARED_HEADERS
#define MLD_CONFIG_PARAMETER_SET 65
#include "mldsa-native/mldsa_native.c"
#undef MLD_CONFIG_PARAMETER_SET
#undef MLD_CONFIG_MULTILEVEL_NO_SHARED

#if defined(_MSC_VER)
#pragma warning(pop)
#endif
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

/* The sizes from FIPS 204, table 2. mldsa_native.c undefines its own names for them. */
#define MOONBASE_MLDSA44_SIGNATURE_BYTES 2420
#define MOONBASE_MLDSA44_PUBLIC_KEY_BYTES 1312
#define MOONBASE_MLDSA65_SIGNATURE_BYTES 3309
#define MOONBASE_MLDSA65_PUBLIC_KEY_BYTES 1952

static int moonbase_mldsa_arguments_valid(const unsigned char* signature, size_t signature_length,
                                          size_t expected_signature_length,
                                          const unsigned char* message, size_t message_length,
                                          const unsigned char* context, size_t context_length,
                                          const unsigned char* public_key, size_t public_key_length,
                                          size_t expected_public_key_length)
{
    return signature != NULL && public_key != NULL
        && signature_length == expected_signature_length
        && public_key_length == expected_public_key_length
        && (message != NULL || message_length == 0)
        && (context != NULL || context_length == 0);
}

int moonbase_mldsa44_verify(const unsigned char* signature, size_t signature_length,
                            const unsigned char* message, size_t message_length,
                            const unsigned char* context, size_t context_length,
                            const unsigned char* public_key, size_t public_key_length)
{
    if (!moonbase_mldsa_arguments_valid(signature, signature_length, MOONBASE_MLDSA44_SIGNATURE_BYTES,
                                        message, message_length, context, context_length,
                                        public_key, public_key_length, MOONBASE_MLDSA44_PUBLIC_KEY_BYTES)) {
        return -1;
    }
    return moonbase_mldsa_impl44_verify(signature, message, message_length, context, context_length, public_key) == 0
        ? 0
        : -1;
}

int moonbase_mldsa65_verify(const unsigned char* signature, size_t signature_length,
                            const unsigned char* message, size_t message_length,
                            const unsigned char* context, size_t context_length,
                            const unsigned char* public_key, size_t public_key_length)
{
    if (!moonbase_mldsa_arguments_valid(signature, signature_length, MOONBASE_MLDSA65_SIGNATURE_BYTES,
                                        message, message_length, context, context_length,
                                        public_key, public_key_length, MOONBASE_MLDSA65_PUBLIC_KEY_BYTES)) {
        return -1;
    }
    return moonbase_mldsa_impl65_verify(signature, message, message_length, context, context_length, public_key) == 0
        ? 0
        : -1;
}
