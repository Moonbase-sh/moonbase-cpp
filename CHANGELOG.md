# [4.20.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.19.0...v4.20.0) (2026-12-16)


### Features

* swap a license the app can't verify for one it can, through /validate ([#62](https://github.com/Moonbase-sh/moonbase-cpp/issues/62)) ([b5adf2f](https://github.com/Moonbase-sh/moonbase-cpp/commit/b5adf2f3315eec7fc4b7b4432d675d00cf7ab7be))

# [4.19.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.18.0...v4.19.0) (2026-12-16)


### Features

* record customer activities for segments in Moonbase ([#61](https://github.com/Moonbase-sh/moonbase-cpp/issues/61)) ([bac8f84](https://github.com/Moonbase-sh/moonbase-cpp/commit/bac8f8424058a0595991f052e85191040cebf11a))

# [4.18.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.17.0...v4.18.0) (2026-12-09)


### Features

* convert moonbase_JUCEClient licenses so users move without activating again ([#59](https://github.com/Moonbase-sh/moonbase-cpp/issues/59)) ([eb6b352](https://github.com/Moonbase-sh/moonbase-cpp/commit/eb6b352214f46e736edb51e8b937b3523f4f0f4e))

# [4.17.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.16.1...v4.17.0) (2026-12-08)


### Features

* verify license tokens against your account's key set, ML-DSA included ([#58](https://github.com/Moonbase-sh/moonbase-cpp/issues/58)) ([3133240](https://github.com/Moonbase-sh/moonbase-cpp/commit/3133240af98cca0d48ad71eb1288ae08b20cecf6))

## [4.16.1](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.16.0...v4.16.1) (2026-11-27)


### Bug Fixes

* **juce:** fade the first screen in place and keep appear() from replaying the fade ([#56](https://github.com/Moonbase-sh/moonbase-cpp/issues/56)) ([cc60fcc](https://github.com/Moonbase-sh/moonbase-cpp/commit/cc60fcc1c6837c607bed11fadd0163ac9d3ddc7a))

# [4.16.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.15.0...v4.16.0) (2026-11-25)


### Features

* migrate licenses from another licensing system ([#55](https://github.com/Moonbase-sh/moonbase-cpp/issues/55)) ([41bf4cd](https://github.com/Moonbase-sh/moonbase-cpp/commit/41bf4cd444fb167504727c0360d17abb48c44882))

# [4.15.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.14.0...v4.15.0) (2026-11-23)


### Features

* support the revocable claim, hiding Deactivate when it is false ([#54](https://github.com/Moonbase-sh/moonbase-cpp/issues/54)) ([89a2da0](https://github.com/Moonbase-sh/moonbase-cpp/commit/89a2da0b1c31b6d9514eb4dc1400b080e26d692c))

# [4.14.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.13.4...v4.14.0) (2026-11-20)


### Features

* start a trial on the device without the browser ([#53](https://github.com/Moonbase-sh/moonbase-cpp/issues/53)) ([f516f3d](https://github.com/Moonbase-sh/moonbase-cpp/commit/f516f3d6f033b1d6a9980b435af261158a56227d))

## [4.13.4](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.13.3...v4.13.4) (2026-11-09)


### Bug Fixes

* count a validation ahead of the device clock as overdue ([#51](https://github.com/Moonbase-sh/moonbase-cpp/issues/51)) ([e17bc4b](https://github.com/Moonbase-sh/moonbase-cpp/commit/e17bc4b4091a890c9a662979d30416819f39a02a))

## [4.13.3](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.13.2...v4.13.3) (2026-11-02)


### Bug Fixes

* delete a revoked license so an offline launch can't unlock it ([#50](https://github.com/Moonbase-sh/moonbase-cpp/issues/50)) ([eda1bee](https://github.com/Moonbase-sh/moonbase-cpp/commit/eda1beecf979d283eca32590a4cc63830a9edb0c))

## [4.13.2](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.13.1...v4.13.2) (2026-10-28)


### Bug Fixes

* let Moonbase decide whether a release can be downloaded ([#49](https://github.com/Moonbase-sh/moonbase-cpp/issues/49)) ([93e13ac](https://github.com/Moonbase-sh/moonbase-cpp/commit/93e13ac6d19a318669b130574d30796052e26272))

## [4.13.1](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.13.0...v4.13.1) (2026-10-28)


### Bug Fixes

* **juce:** fail the build on Linux when JUCE is built without curl ([#48](https://github.com/Moonbase-sh/moonbase-cpp/issues/48)) ([f9b49ef](https://github.com/Moonbase-sh/moonbase-cpp/commit/f9b49efa2681dcb2a1c4fc7cdc0e80ff15512e35)), closes [#error](https://github.com/Moonbase-sh/moonbase-cpp/issues/error) [#error](https://github.com/Moonbase-sh/moonbase-cpp/issues/error)

# [4.13.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.12.0...v4.13.0) (2026-10-20)


### Features

* support licenses that cover only some versions ([#46](https://github.com/Moonbase-sh/moonbase-cpp/issues/46)) ([b916da3](https://github.com/Moonbase-sh/moonbase-cpp/commit/b916da33530d09ff56b16a87ffe5e55b9898eb3b))

# [4.12.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.11.0...v4.12.0) (2026-10-20)


### Features

* add-on (sub-product) seats, trials and listing ([#45](https://github.com/Moonbase-sh/moonbase-cpp/issues/45)) ([a2ae91c](https://github.com/Moonbase-sh/moonbase-cpp/commit/a2ae91c0f330bdf64674caf55995bd81a70ea889))

# [4.11.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.10.1...v4.11.0) (2026-10-19)


### Features

* **juce:** support JUCE 9 ([#47](https://github.com/Moonbase-sh/moonbase-cpp/issues/47)) ([6229287](https://github.com/Moonbase-sh/moonbase-cpp/commit/6229287beedc02473fca6e01fac7303cec717f2b))

## [4.10.1](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.10.0...v4.10.1) (2026-10-17)


### Bug Fixes

* **juce:** offer the activation link when the browser can't be opened ([#44](https://github.com/Moonbase-sh/moonbase-cpp/issues/44)) ([e5b2dc9](https://github.com/Moonbase-sh/moonbase-cpp/commit/e5b2dc9bbbc219144d2afd14ad232932d2cc6ebd))

# [4.10.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.9.2...v4.10.0) (2026-10-13)


### Features

* **juce:** show endless trials without a countdown ([#42](https://github.com/Moonbase-sh/moonbase-cpp/issues/42)) ([a664cda](https://github.com/Moonbase-sh/moonbase-cpp/commit/a664cda884b28e29a2671f6a4e159efb370ea72a))

## [4.9.2](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.9.1...v4.9.2) (2026-10-12)


### Bug Fixes

* cancel license lock waits on teardown and write the license atomically ([#41](https://github.com/Moonbase-sh/moonbase-cpp/issues/41)) ([afec538](https://github.com/Moonbase-sh/moonbase-cpp/commit/afec538d0d1385c5bdc51314369d022216d61e61))

## [4.9.1](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.9.0...v4.9.1) (2026-10-09)


### Bug Fixes

* stop treating a closed store as an invalid license ([#40](https://github.com/Moonbase-sh/moonbase-cpp/issues/40)) ([f9d8e09](https://github.com/Moonbase-sh/moonbase-cpp/commit/f9d8e0946313702ab44f927337f53fa807637161))

# [4.9.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.8.0...v4.9.0) (2026-10-07)


### Features

* **juce:** present the activation overlay when the plugin locks, and say why ([#39](https://github.com/Moonbase-sh/moonbase-cpp/issues/39)) ([8d29297](https://github.com/Moonbase-sh/moonbase-cpp/commit/8d29297f34b4513d6281b72323f7e6e0c133405a))

# [4.8.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.7.1...v4.8.0) (2026-10-05)


### Features

* **juce:** lock on expiry mid-session and keep plugin instances in sync ([#38](https://github.com/Moonbase-sh/moonbase-cpp/issues/38)) ([2028331](https://github.com/Moonbase-sh/moonbase-cpp/commit/2028331844005ca3ed30f8e2a2d41f7602ac1a82))

## [4.7.1](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.7.0...v4.7.1) (2026-10-05)


### Bug Fixes

* activate on Windows machines with a non-ASCII computer name ([#37](https://github.com/Moonbase-sh/moonbase-cpp/issues/37)) ([87816c4](https://github.com/Moonbase-sh/moonbase-cpp/commit/87816c4c1bbc14f31a158364d7aeec6cb1d706d6))

# [4.7.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.6.0...v4.7.0) (2026-10-03)


### Features

* handle every error the Moonbase API can return ([#36](https://github.com/Moonbase-sh/moonbase-cpp/issues/36)) ([39460df](https://github.com/Moonbase-sh/moonbase-cpp/commit/39460dfa4e26835664fd302b8fed3a089c0b6ba0))

# [4.6.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.5.1...v4.6.0) (2026-10-02)


### Features

* rate limit activation polls and end expired or cancelled requests cleanly ([#35](https://github.com/Moonbase-sh/moonbase-cpp/issues/35)) ([1787105](https://github.com/Moonbase-sh/moonbase-cpp/commit/178710532d385df9d1c2d4b28d6f27b6b0640435))

## [4.5.1](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.5.0...v4.5.1) (2026-09-30)


### Bug Fixes

* keep license paths intact under non-ASCII Windows user folders ([#34](https://github.com/Moonbase-sh/moonbase-cpp/issues/34)) ([5aed455](https://github.com/Moonbase-sh/moonbase-cpp/commit/5aed4559c924858b6371b667de5a958ceb3efcb7))

# [4.5.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.4.1...v4.5.0) (2026-09-30)


### Features

* **juce:** let JUCE projects add the module through FetchContent ([#32](https://github.com/Moonbase-sh/moonbase-cpp/issues/32)) ([1717a08](https://github.com/Moonbase-sh/moonbase-cpp/commit/1717a080fa94e9d4872ed89638ca3f50694c7e6d))

## [4.4.1](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.4.0...v4.4.1) (2026-09-30)


### Bug Fixes

* keep the file lock free of MSVC C4996 ([#31](https://github.com/Moonbase-sh/moonbase-cpp/issues/31)) ([9c3c9d3](https://github.com/Moonbase-sh/moonbase-cpp/commit/9c3c9d3d42f6642d87f0528248877e4217ce0793))

# [4.4.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.3.1...v4.4.0) (2026-09-16)


### Features

* **juce:** let an integration append its own client info segment ([#30](https://github.com/Moonbase-sh/moonbase-cpp/issues/30)) ([8ced84e](https://github.com/Moonbase-sh/moonbase-cpp/commit/8ced84e4ca64b74bb3b1a0416e786ef94e0aa85b))

## [4.3.1](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.3.0...v4.3.1) (2026-09-16)


### Bug Fixes

* **juce:** keep the module header includable under `using namespace juce` ([#29](https://github.com/Moonbase-sh/moonbase-cpp/issues/29)) ([a126bd4](https://github.com/Moonbase-sh/moonbase-cpp/commit/a126bd40acd8b4390652735ee14ecd0fd9f7e1a8))

# [4.3.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.2.0...v4.3.0) (2026-09-15)


### Features

* **juce:** build the module on JUCE 6.1.3, 7.x and 8.x ([#28](https://github.com/Moonbase-sh/moonbase-cpp/issues/28)) ([dbc2a41](https://github.com/Moonbase-sh/moonbase-cpp/commit/dbc2a41dd6ec1343af7c597b41fe9243c953014a))

# [4.2.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.1.0...v4.2.0) (2026-08-21)


### Features

* **juce:** theme the activation UI from ActivationConfig ([#25](https://github.com/Moonbase-sh/moonbase-cpp/issues/25)) ([a477131](https://github.com/Moonbase-sh/moonbase-cpp/commit/a477131e602556923d280dce056d85d8afbfe31d)), closes [#23](https://github.com/Moonbase-sh/moonbase-cpp/issues/23)

# [4.1.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.0.1...v4.1.0) (2026-08-11)


### Features

* request an offline license from the browser activation flow ([#20](https://github.com/Moonbase-sh/moonbase-cpp/issues/20)) ([391468a](https://github.com/Moonbase-sh/moonbase-cpp/commit/391468aa0eaa83bc8900ca01781d8f83888c1f25))

## [4.0.1](https://github.com/Moonbase-sh/moonbase-cpp/compare/v4.0.0...v4.0.1) (2026-08-10)


### Bug Fixes

* **juce:** give the trial pill honest side padding ([#22](https://github.com/Moonbase-sh/moonbase-cpp/issues/22)) ([a39e872](https://github.com/Moonbase-sh/moonbase-cpp/commit/a39e872fb9d40c6799c331a6cd0769cbf92dba65))

# [4.0.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v3.3.0...v4.0.0) (2026-08-02)


* feat!: adopt the Moonbase device fingerprint spec v2 for device ids ([#19](https://github.com/Moonbase-sh/moonbase-cpp/issues/19)) ([c7c222a](https://github.com/Moonbase-sh/moonbase-cpp/commit/c7c222a52b462d167c72b729c76e62a5ba6eeb24))


### BREAKING CHANGES

* The default device id now follows the cross-SDK Moonbase device
fingerprint spec (`moonbase:fingerprint:v2`, vendored as FINGERPRINT_SPEC.md and
pinned by tests/vectors/fingerprint-vectors.json). Existing device-bound licenses
must be re-activated, which consumes an activation seat and resets any
device-scoped trial. To avoid that, wrap the default in
moonbase::migrating_device_id_resolver together with
moonbase::legacy_cpp_device_id_resolver and/or
moonbase::juce_integration::legacy_juce_device_id_resolver; see "Migrating from
3.x" in README.md.

moonbase::fingerprint_provider is renamed to moonbase::device_id_resolver and
static_fingerprint_provider to static_device_id_resolver, with deprecated aliases
kept until 5.0.0 (define MOONBASE_DISABLE_DEPRECATED_ALIASES to compile them out).
default_fingerprint_provider now resolves to the spec resolver; the previous
algorithm is preserved verbatim as moonbase::legacy_cpp_device_id_resolver.
licensing::fingerprint() is deprecated in favour of licensing::device_resolver().

A device mismatch now throws moonbase::license_device_mismatch_error
(error_type::license_device_mismatch), which derives from license_invalid_error so
existing catch sites and the offline grace period still behave, but code switching
on error_type::license_invalid must add the case. A machine with no readable
hardware identity now throws moonbase::insufficient_device_identity_error
(error_type::device_identity_unavailable) instead of silently hashing the host
name; opt back in with moonbase_device_id_resolver_options::fallback, or
ActivationConfig::allowDeviceNameFallback, neither of which applies on iOS or
Android where the host name is the same on every device.

* refactor: read iOS and Android identity in the core, not through JUCE

The device fingerprint is meant to be framework-independent, and it was for
macOS, Linux and Windows: the core SDK reads IOKit, sysfs and the firmware table
itself. iOS and Android were the odd ones out, implemented in the JUCE module and
then duplicated into the OnlineUnlockStatus bridge so it had something to use.
Two copies of the same readers, and neither available to a non-JUCE consumer.

Both now live in moonbase_device_id_resolver.hpp alongside the others.
identifierForVendor is reached through the Objective-C runtime's C API, so the
header stays plain C++ with no framework and no .mm file. ANDROID_ID goes through
plain JNI from the NDK.

Android needs one thing a native library genuinely cannot obtain by itself, an
application Context, so the host supplies it once via
moonbase::android::set_jni_environment(vm, context). The JUCE module calls that
from the controller; a non-JUCE app calls it from JNI_OnLoad. Until it is called
Android resolves to insufficient_device_identity_error rather than to a constant,
which is the honest answer for a machine the SDK cannot identify.

Deletes modules/moonbase_licensing/juce/{ios,android}_device_id_resolver.h and
the bridge's copy of them, and collapses
ActivationConfig::defaultDeviceIdResolver() back to a single resolver, since
there is no longer a platform for which the core one is wrong. Net 169 lines
removed from the JUCE surface.

No device id changes: the iOS material is the same identifierForVendor,
normalized the same way, and Android was previously unreachable from the core at
all.

* fix: replace std::call_once memoization, which deadlocks under ThreadSanitizer

The sanitizers workflow was not slow, it was hung. Its log stops dead at
"Start 22: a failed identity read is retried, not cached" and sits there until
the 20-minute timeout kills it. Everything before that is fast: tests 1-21 take
about one second under TSan, including the 8-thread memoization test (0.02s) and
the 20,000-iteration SMBIOS sweep (0.17s). TSan overhead was never the issue.

moonbase_device_id_resolver::description() lets
insufficient_device_identity_error escape the std::call_once callable on purpose,
so a machine that is momentarily unreadable retries instead of caching the
failure. libstdc++ implements call_once on pthread_once, and TSan's pthread_once
interceptor does not model the reset that the exception path performs, so the
*second* call blocks forever. That is exactly what test 22 does, and it is why
ASan and UBSan pass on the same libstdc++ while TSan does not.

Replaces both memos, and the one in migrating_device_id_resolver whose
allocations can also throw, with a mutex and a flag set only after the value is
stored. Same semantics, including the deliberate retry, without depending on the
one corner of call_once that is fragile. Returning a reference stays safe because
neither value is mutated once its flag is set, and the lock provides the
happens-before edge.

Worth fixing in the header rather than skipping the test: any consumer running
TSan against a machine with no readable hardware identity would hit the same
deadlock in shipped code.

# [3.3.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v3.2.0...v3.3.0) (2026-06-29)


### Features

* in-app "Update available" view with release notes and installer download ([#18](https://github.com/Moonbase-sh/moonbase-cpp/issues/18)) ([7aee6e6](https://github.com/Moonbase-sh/moonbase-cpp/commit/7aee6e6f6e8fe2003d2cb0797c58be899d6a7663))

# [3.2.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v3.1.0...v3.2.0) (2026-06-26)


### Bug Fixes

* sync package-lock.json so the release workflow's npm ci succeeds ([#17](https://github.com/Moonbase-sh/moonbase-cpp/issues/17)) ([8f606b3](https://github.com/Moonbase-sh/moonbase-cpp/commit/8f606b3bdf84c72c80aecd439d457e00e61b20f6)), closes [#14](https://github.com/Moonbase-sh/moonbase-cpp/issues/14)


### Features

* actionable HTTP and license-file permission errors ([#16](https://github.com/Moonbase-sh/moonbase-cpp/issues/16)) ([91523c2](https://github.com/Moonbase-sh/moonbase-cpp/commit/91523c2c1554cede957289b665bfd29667007817))
* moonbase_licensing JUCE 8 module with native activation UI ([#14](https://github.com/Moonbase-sh/moonbase-cpp/issues/14)) ([2c434a6](https://github.com/Moonbase-sh/moonbase-cpp/commit/2c434a6662e2878904f3bbff311155a2b4a03d14)), closes [hi#contrast](https://github.com/hi/issues/contrast)

# [3.1.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v3.0.0...v3.1.0) (2026-06-16)


### Features

* add offline activation flow ([#13](https://github.com/Moonbase-sh/moonbase-cpp/issues/13)) ([e680e74](https://github.com/Moonbase-sh/moonbase-cpp/commit/e680e748f3b0e7091fd76a7c6b59674b171c36c4))

# [3.0.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v2.2.0...v3.0.0) (2026-05-18)


* refactor!: improve C++ SDK header hygiene ([#10](https://github.com/Moonbase-sh/moonbase-cpp/issues/10)) ([29aeb56](https://github.com/Moonbase-sh/moonbase-cpp/commit/29aeb562e99735fe5518190f802b4f624a9d679b))


### BREAKING CHANGES

* moonbase::platform::linux was renamed to moonbase::platform::linux_os.

* fix: keep file lock header free of Win32 macros

# [2.2.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v2.1.0...v2.2.0) (2026-05-18)


### Features

* deduplicate online license re-validation across plugin instances ([#11](https://github.com/Moonbase-sh/moonbase-cpp/issues/11)) ([f095246](https://github.com/Moonbase-sh/moonbase-cpp/commit/f09524609ad6cec320f457e811099b61e1b746ac))

# [2.1.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v2.0.0...v2.1.0) (2026-05-09)


### Features

* add revoke_activation for online-activated licenses ([#8](https://github.com/Moonbase-sh/moonbase-cpp/issues/8)) ([35c27e6](https://github.com/Moonbase-sh/moonbase-cpp/commit/35c27e67f2b6f863e014fd11d7a35570471e7398))

# [2.0.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v1.1.0...v2.0.0) (2026-05-09)


* feat!: add validate_token_online with grace period and cadence ([#6](https://github.com/Moonbase-sh/moonbase-cpp/issues/6)) ([fd4780b](https://github.com/Moonbase-sh/moonbase-cpp/commit/fd4780b6e330e99f44652a22899bdd8edf2aa511))


### BREAKING CHANGES

* licensing::validate_token has been renamed to
licensing::validate_token_local to make the local-only semantics explicit
alongside the new validate_token_online.

* docs(juce): use validate_token_online in bridge and document grace/cadence

MoonbaseUnlockStatus::tryLoadStoredLicense now defaults to
validate_token_online, persists the refreshed token so the cadence/grace
clock advances across restarts, and catches transport-past-grace failures
as "not unlocked" instead of letting them propagate into the host. Adds an
online=false escape hatch for callers that need pure local validation.

Updates docs/juce.md to describe the new defaults, the two licensing_options
knobs (online_validation_min_interval, online_validation_grace_period), the
offline-token guarantee, and the synchronous-call caveat.

* feat(juce): add async tryLoadStoredLicenseAsync that never blocks the host

The synchronous tryLoadStoredLicense path is fine for CLI tools and
standalone apps but a real plugin can't afford to block the host's
plugin-load thread on libcurl. The new async variant runs local validation
inline (so the plugin loads optimistically unlocked from cached state) and
performs the online check on a juce::Thread, marshalling the result back to
the message thread via callAsync. A juce::WeakReference protects the
continuation from a destroyed bridge, and licensing_ is now held via
shared_ptr so the background thread can safely outlive a teardown
mid-request.

The result enum (Refreshed / LockedInvalid / LockedExpired / Unreachable /
OfflineToken / NoStoredLicense / LocalInvalid) lets UI code distinguish
"server unreachable past grace" from "license revoked" if it cares; for
most callers, just calling refreshLabel() (or equivalent) on the bridge's
unlock state is enough.

PluginActivationComponent now uses the async variant. docs/juce.md
documents both code paths and recommends async for plugins.

* fix: address review on grace/throttle interaction and async correctness

- validate_token_online's throttle skip now requires the token age to be
  within both online_validation_min_interval AND online_validation_grace_period.
  Previously a min_interval longer than the grace period silently extended
  "max age without an online check" past its advertised limit (e.g. min=30d,
  grace=7d would never revalidate during days 1-29). Adds a test that pins
  the new behavior with min_interval > grace_period.

- tryLoadStoredLicenseAsync now always marshals state mutation and the
  callback through juce::MessageManager::callAsync, including the
  early-return paths (NoStoredLicense, LocalInvalid, OfflineToken). The doc
  promised message-thread delivery but those cases fired synchronously on
  the caller's thread, which is a problem because hosts often construct
  AudioProcessors off the message thread.

- Adds an atomic generation counter on the bridge. tryLoadStoredLicense*,
  pollPendingActivation (on success), and clearLicense bump it; async
  continuations capture the value at request time and silently drop both
  state mutation and callback if a newer call has superseded them. This
  prevents a slow online check from resurrecting a license the user just
  cleared, or clobbering a freshly activated one.

* docs(juce): persist license to disk and surface validated_at in the example

The standalone example app now wires a file_license_store under the
platform's per-user app data directory (so activation actually survives
restart) and displays the license's validated_at claim alongside the email
and expiry — handy for seeing the cadence/grace clock advance on each
launch.

# [1.1.0](https://github.com/Moonbase-sh/moonbase-cpp/compare/v1.0.1...v1.1.0) (2026-05-09)


### Features

* add JUCE integration bridge with runnable example ([#4](https://github.com/Moonbase-sh/moonbase-cpp/issues/4)) ([b62c506](https://github.com/Moonbase-sh/moonbase-cpp/commit/b62c506b1ae879251f8e7e99854e298e2422f3dd))

## [1.0.1](https://github.com/Moonbase-sh/moonbase-cpp/compare/v1.0.0...v1.0.1) (2026-05-09)


### Bug Fixes

* register each doctest case with CTest individually ([#3](https://github.com/Moonbase-sh/moonbase-cpp/issues/3)) ([0fd4669](https://github.com/Moonbase-sh/moonbase-cpp/commit/0fd466912800c130f9cb4050ddd6768d0db1c4b9))

# 1.0.0 (2026-05-09)


### Features

* initial Moonbase C++ activation SDK ([#1](https://github.com/Moonbase-sh/moonbase-cpp/issues/1)) ([66d9722](https://github.com/Moonbase-sh/moonbase-cpp/commit/66d9722796ca14d13ab98b3f99b96f37ce14ad71))
