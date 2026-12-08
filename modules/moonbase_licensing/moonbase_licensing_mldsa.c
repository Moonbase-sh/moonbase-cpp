/*
 * C compilation unit for the moonbase_licensing JUCE module: the bundled
 * mldsa-native, which verifies the ML-DSA half of ML-DSA-44-ES256 and
 * ML-DSA-65-ES384 license tokens (see moonbase/detail/mldsa/README.md).
 *
 * It is C, so it can't join the module's C++ unit. Projucer and juce_add_module
 * both compile every <module name>*.c file at the module root, so nothing needs
 * adding to a project. With CMake, the project needs the C language enabled,
 * which project() does unless LANGUAGES leaves it out.
 */

#include "moonbase/detail/mldsa/mldsa_verify.c"
