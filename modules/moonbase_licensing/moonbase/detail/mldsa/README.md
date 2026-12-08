# Bundled mldsa-native

The ML-DSA half of `ML-DSA-44-ES256` and `ML-DSA-65-ES384` license token signatures is
verified with [mldsa-native](https://github.com/pq-code-package/mldsa-native), a C implementation of
ML-DSA (FIPS 204) supported by the Post-Quantum Cryptography Alliance, whose memory
safety and type safety upstream checks with CBMC on every change. It is bundled so the
SDK needs no crypto library with ML-DSA support (OpenSSL gained it only in 3.5).

| | |
| --- | --- |
| Version | [v2.1.0](https://github.com/pq-code-package/mldsa-native/releases/tag/v2.1.0) |
| Commit | `c9999d77599a9f0f0281ad745ad59a83f177b22c` |
| License | Apache-2.0 OR ISC OR MIT ([`LICENSE`](LICENSE)) |

## What is here

- `mldsa-native/`: files from upstream's `mldsa/` folder at that commit, **unmodified**.
  Only the portable C build is kept: the assembly bundle (`mldsa_native_asm.S`), the
  per-architecture backends (`src/native/`, `src/fips202/native/`) and the source tree's
  `README.md` are left out.
- `mldsa_config.h`: the configuration, read through `MLD_CONFIG_FILE`. ML-DSA-44 and
  ML-DSA-65, verification only, every function `static`. Everything else comes from
  upstream's default `mldsa-native/mldsa_native_config.h`, which it includes.
- `mldsa_verify.c` / `mldsa_verify.h`: the two functions the SDK calls,
  `moonbase_mldsa44_verify` and `moonbase_mldsa65_verify`. The file builds mldsa-native
  as a single compilation unit once per parameter set, the way upstream's multi-level
  build does, with the code both share compiled once. It is C: the CMake target and the
  JUCE module compile it for you.

## Updating

1. Download the new release and copy the same files over `mldsa-native/`, plus `LICENSE`.
2. Check upstream's `mldsa_native_config.h` and `mldsa_native.c` for renamed options or
   files, and the verify function's signature in `src/sign.h`.
3. Update the version and commit above, run `scripts/sync-juce-module.sh`, and run the test
   suites: `tests/vectors/signature-vectors.json` must still pass on every backend.
