/*
 * Configuration for the bundled mldsa-native (see README.md beside this file).
 * mldsa_verify.c points MLD_CONFIG_FILE here. Only what differs from
 * upstream's defaults is set here; upstream's own configuration file, included
 * unmodified at the end, supplies the rest.
 */
#ifndef MOONBASE_MLDSA_CONFIG_H
#define MOONBASE_MLDSA_CONFIG_H

/*
 * ML-DSA-44 and ML-DSA-65, for the ML-DSA-44-ES256 and ML-DSA-65-ES384
 * composite signatures. mldsa_verify.c sets the parameter set for each copy;
 * the multi-level build adds it to the namespace prefix.
 */
#define MLD_CONFIG_MULTILEVEL_BUILD

/* Verification only: no key generation and no signing, so no randomness. */
#define MLD_CONFIG_NO_KEYPAIR_API
#define MLD_CONFIG_NO_SIGN_API
#define MLD_CONFIG_NO_RANDOMIZED_API

/*
 * One compilation unit with every function static. mldsa_verify.c exports the
 * only symbols, so this copy cannot clash with another copy of mldsa-native
 * linked into the same binary.
 */
#define MLD_CONFIG_NAMESPACE_PREFIX moonbase_mldsa_impl
#define MLD_CONFIG_INTERNAL_API_QUALIFIER static
#define MLD_CONFIG_EXTERNAL_API_QUALIFIER static

#include "mldsa-native/mldsa_native_config.h"

#endif /* MOONBASE_MLDSA_CONFIG_H */
