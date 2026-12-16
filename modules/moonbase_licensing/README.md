# moonbase_licensing: JUCE module

License activation for JUCE apps and plugins, with a polished built-in UI, in one
drop-in [JUCE module](https://github.com/juce-framework/JUCE/blob/master/docs/JUCE%20Module%20Format.md).
Add the module, fill in three fields, show one component.

<p align="center">
  <img src="../../assets/moonbase-juce-welcome.png" width="66%"
       alt="Welcome screen: the product logo and name, an 'Activate Solstice' heading, the line 'Unlock the full plugin through your Helio Audio account.', an 'Activate online' button, a 'No internet? Activate offline' link, and a 'Licensing secured by moonbase' footer.">
</p>
<p align="center"><em>Where activation starts: one button for the browser flow, an offline fallback, and your branding.</em></p>

<p align="center">
  <img src="../../assets/moonbase-juce-trial.png" width="49%"
       alt="Trial screen: a free-trial panel with days remaining, a progress bar, and an Unlock full version button.">
  <img src="../../assets/moonbase-juce-license.png" width="49%"
       alt="License details screen: licensed-to name, email, plan, activation type, expiry, seat count, and a Deactivate this device button.">
</p>

## Features

- **Native integration.** Talks to the Moonbase licensing API directly: online
  (browser) activation, offline (machine-file) activation, validation with a grace
  period, and server-side deactivation. Not a `juce::OnlineUnlockStatus` wrapper. (If
  you want that bridge instead, see [`examples/juce/`](../../examples/juce/).)
- **Cross-SDK device identity.** Implements the
  [Moonbase device fingerprint spec](../../FINGERPRINT_SPEC.md) v2, so a license
  activated in a web or Electron app built on `@moonbase.sh/licensing` validates in
  your plugin, and the other way round. No subprocess is spawned and no root-only
  file is read, so it works inside a sandboxed host and gives the same id whether or
  not the process is elevated. iOS and Android have no identifier unrelated apps can
  read, so they get a *scoped* spec id (`mbd2s_`) that is stable within the
  platform's own scope but not cross-SDK. Every reader lives in the core SDK, which
  needs no framework, so a non-JUCE app on the same device computes the same id; see
  [`docs/juce-module.md`](../../docs/juce-module.md#ios-and-android-use-a-scoped-identity).
  **Changed in 4.0.0**: see [Upgrading from 3.x](#upgrading-from-3x) if you have
  already shipped.
- **Built-in UI.** A configurable, themeable `ActivationComponent` (and one-call
  `ActivationDialog`) covering every state (welcome, activating, success, offline,
  trial, trial expired, upgrade needed, license details, and update-available), with
  animated transitions and drag-and-drop for offline license files. Designed to sit as a modal
  over your plugin and lock it until activated.
- **Add-ons.** `controller.hasSubProduct("drum-kit")` says, on the message thread, whether
  to unlock an add-on the merchant includes in the license, `subProductFlag("drum-kit")`
  gives the audio thread a lock-free copy, and an opt-in add-ons screen
  (`config.showAddOns`) lets the customer try, buy or activate each one.
- **In-app updates.** When the user's license entitles them to a newer release than the
  installed app, an "Update available" screen shows the release notes and downloads the
  new installer for their platform in-app, with progress. It appears automatically when
  the plugin opens, stays reachable from an "Update available" badge on the license
  screen, and "Skip this update" is remembered until a newer version ships. Opt out with
  `config.enableUpdatePrompt = false`.
- **Customer activities.** `controller.recordActivity("exported_mix", {{"format", "wav"}})`
  records what the customer did, for segments in Moonbase to match on. Fire and forget:
  it never blocks the message thread, and a failure never touches the license.
- **Zero third-party dependencies.** HTTP over `juce::WebInputStream`, JSON
  via a bundled `nlohmann/json`, and license token signatures (RS256 and the
  post-quantum ML-DSA-65-ES384 and ML-DSA-44-ES256) via OS-native crypto:
  Security.framework (macOS/iOS), CNG/bcrypt (Windows), system libcrypto (Linux),
  plus a bundled ML-DSA verifier. Nothing to `brew`/`vcpkg` install. On Linux, JUCE
  itself needs libcurl for HTTPS.
- **Batteries included.** Persists the license to a per-user file, fails loud on
  misconfiguration, exposes a diagnostics sink for field debugging, and can attach
  JUCE system/host telemetry to requests. Brandable end to end.

Requires **JUCE 6.1.3 or later** (6.x, 7.x, 8.x and 9.x are all supported) and C++17.
Supports macOS, Windows, Linux, iOS and Android. 6.1.3 is also the version HISE
pins, so the module drops into a HISE project.

<p align="center">
  <img src="../../assets/moonbase-juce-update.png" width="66%"
       alt="Update available screen: an 'Update available' pill, a 'Solstice 1.0.0 is ready' heading, a 'What's new' changelog card, a Download button, and a 'Skip this update' link.">
</p>
<p align="center"><em>The in-app update notification: release notes and a one-click installer download.</em></p>

<p align="center">
  <img src="../../assets/moonbase-juce-license-add-ons.png" width="49%"
       alt="License details screen with an Add-ons row reading '2 active' and a chevron, under the licensed-to, email, plan, activation and expiry rows.">
  <img src="../../assets/moonbase-juce-add-ons.png" width="49%"
       alt="Add-ons screen: 'Laniakea Pack' active on this computer, 'Keys' in its trial with 5 days left and a Buy button, and 'Drum Kit' offering a 7-day free trial at €39 with Buy and Try free buttons.">
</p>
<p align="center"><em>Add-ons: the license view counts the active ones, and the add-ons screen lets the customer try, buy or activate each one.</em></p>

## Add it to your project

Add this repository (as a git submodule, say) and point your build at the module folder.

### CMake

```cmake
juce_add_module(path/to/moonbase-cpp/modules/moonbase_licensing)

target_link_libraries(MyPlugin PRIVATE moonbase_licensing)
```

One file of the module is C, so your project needs C enabled: `project()` does that
unless its `LANGUAGES` leaves C out.

On Linux, leave `JUCE_USE_CURL` on and pass `NEEDS_CURL TRUE` to `juce_add_plugin()`:
JUCE makes HTTPS requests through libcurl there, and the module fails to compile
without it. See [the JUCE module guide](../../docs/juce-module.md#linux-needs-libcurl).

Prefer `FetchContent` to a submodule? Set `MOONBASE_JUCE_MODULE_ONLY` and the
repository adds just this module, with no OpenSSL or CURL lookups. See
[the JUCE module guide](../../docs/juce-module.md#add-it-to-your-project).

### Projucer

*Modules → Add a module → Add a module from a specified folder…* and select
`modules/moonbase_licensing`. The bundled SDK headers and `nlohmann/json` resolve from
the module's own search paths — nothing else to set up.

`juce_animation` is deliberately *not* a declared dependency, since the API the module
needs from it only exists from JUCE 8.0.4. The module detects it: link it and the
transitions run on `juce::Animator`, leave it out and they run on the module's own
equivalent, with the same curves.

The header is safe to include from a translation unit with a file-scope
`using namespace juce;`, in either include order. See
[the JUCE module guide](../../docs/juce-module.md) for the one caveat that comes with
that.

## Configure and use

Only three fields are required; in a plugin the product and manufacturer names default
from your `JucePlugin_Name` / `JucePlugin_Manufacturer` macros.

```cpp
#include <moonbase_licensing/moonbase_licensing.h>
using namespace moonbase::juce_integration;

ActivationConfig config;
config.endpoint  = "https://your-tenant.moonbase.sh";
config.productId = "your-product";
config.keySet    = embeddedKeySetJson;         // your account's key set (JWK Set JSON)
// ...or, as before: config.publicKey = embeddedPublicKeyPem;
// Optional: config.productName / manufacturerName / accent / logo / strings ...
```

Show it as a modal over your editor (locks until activated), or pop it from a menu item:

```cpp
// Embedded modal:
auto activation = std::make_unique<ActivationComponent>(config);
activation->onClose = [this] { /* dismiss the modal */ };
addAndMakeVisible(*activation);

// …or a standalone window:
ActivationDialog::show(config, [](bool wasActivated) { /* update UI */ });
```

Gate your DSP/features on the live license state:

```cpp
if (! activation->controller().license().has_value())
    buffer.clear();   // not activated
```

`controller().license()` is the full `moonbase::license` (`trial`, `expires_at`,
`issued_to.email`, seat counts, sub-product ownership, custom `properties`, …) for
richer gating, and `onActivationChanged` fires whenever it changes (not on screen
navigation). The controller re-checks the license by itself: a trial that ends while the
plugin is open locks then, and an activation in another plugin instance or process is
picked up within a couple of seconds. Whenever the plugin locks, the modal presents
itself again, even if the user closed it earlier (`config.autoPresentOnLock`). It says
why (deactivated, expired, no longer valid, or not verified in time), leaves the host's
keyboard focus alone, and closes again if the license comes back from another instance.
A license that doesn't cover the running version (one whose updates ended before it came
out, say) locks too, but stays stored, and the modal offers the upgrade.

## Going further

- **Branding** — everything in `ActivationConfig` after the connection fields is UI:
  names, accent colour, logo `Drawable`, overridable copy (`config.strings`), trial
  length + feature list, the removable Moonbase badge, and the activation URL.
  Re-skin deeper with `config.palette` (every other colour, one token per role) and
  `config.fonts` (your typefaces for heading / body / mono). Both are read when the
  component is built, so set them on the config rather than after the fact.
- **Refresh entitlements** — `controller().refreshLicense()` re-validates online so a
  freshly purchased sub-product/upgrade loads without a restart (async, silent, with an
  optional completion callback).
- **App updates.** Set `config.applicationVersion` (or rely on `JucePlugin_VersionString`)
  and the update screen surfaces whenever the user's license entitles them to a newer
  release. It pops automatically on open (`config.autoPresentUpdate`), downloads installers
  into `config.downloadDirectory` (defaults to Downloads), and is fully optional
  (`config.enableUpdatePrompt = false`).
- **Record activities.** `controller().recordActivity()` records what the customer does,
  such as turning on a feature, for Moonbase segments to match on (async, one at a time,
  best-effort, with an optional completion callback).
- **Licenses from another system.** `config.findLicenseToMigrate` returns the license an
  earlier licensing system left, and `start()` exchanges it for a Moonbase license so the
  customer doesn't activate again. See
  [`docs/license-migration.md`](../../docs/license-migration.md), and
  [below](#moving-from-moonbase_juceclient) for Moonbase's earlier JUCE module.
- **Licenses the plugin can't verify.** With a key set that leaves out the RSA key, an
  RSA-signed license already on the computer, or one Moonbase Hub saved, is sent to
  Moonbase at `start()` and when the license file changes, and swapped for one signed with
  a key the plugin holds. Until Moonbase can be reached, the plugin locks as `Unverified`
  and keeps the license for the next launch. See
  [Licenses the app can't verify](../../docs/core-sdk.md#licenses-the-app-cant-verify).
- **Persistence** — the validated license is stored at
  `userApplicationDataDirectory/<manufacturer>/<product>/license.mb` by default
  (override with `config.licenseFile`).
- **Diagnostics** — `config.onDiagnostic` receives the underlying reason behind any
  friendly error (bad config, rejected token, unreachable server).
- **Telemetry** — `config.analytics.enabled = true` attaches JUCE system/host metadata
  (OS, CPU, DAW host, plugin format, …) to activation requests; add your own via
  `config.metadata` / `config.onCollectMetadata`.
- **Building on top of the module.** A framework or wrapper that embeds it identifies
  itself with `config.clientInfo << " HISE/4.1.0"`, which is appended to the `User-Agent`
  after the module's own `moonbase-juce/<version>` segment rather than replacing it.

See [`docs/juce-module.md`](../../docs/juce-module.md) for the full guide and
[`examples/juce-native/`](../../examples/juce-native/) for a runnable sample app.

## Moving from `moonbase_JUCEClient`

Coming from Moonbase's earlier JUCE module? Name the license it kept, and on its first
start the module has Moonbase convert it, so your users don't activate again and keep
their seats and trials. Each device moves to the cross-SDK device id as it converts:

```cpp
// licenseFileLocation in the old module's moonbase_api_config.json
config.juceClientLicenseFile = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                                   .getChildFile ("Your Company/Your Plugin/license.mb");
```

When that is the same file as `config.licenseFile`, the converted license replaces it.

[Migrating from `moonbase_JUCEClient`](../../docs/migration-juceclient.md) covers the
rest: keeping the old device id instead, the configuration and API mapping, running both
side by side, and what to test.

## Upgrading from 3.x

The device id changed in 4.0.0: the module now computes the cross-SDK
[fingerprint spec](../../FINGERPRINT_SPEC.md) id instead of
`juce::SystemStats::getUniqueDeviceID()`. If your plugin already has activated
users, their licenses are bound to the old id and will fail to validate, locking
them out until they re-activate, which consumes a fresh activation seat and resets
any device-scoped trial.

**iOS and Android are affected too.** They move to a scoped spec id (`mbd2s_`, from
`identifierForVendor` and `ANDROID_ID`) rather than the raw `getUniqueDeviceID()`
string, so the same migrating resolver applies. See
[iOS and Android use a scoped identity](../../docs/juce-module.md#ios-and-android-use-a-scoped-identity).

One line avoids that:

```cpp
config.deviceIdResolver = std::make_shared<moonbase::migrating_device_id_resolver>(
    // The platform default, NOT moonbase_device_id_resolver directly: on iOS and
    // Android that has no identity to read and throws, and a migrating resolver
    // asks its current resolver for an id before consulting any historical one,
    // so hard-coding it locks mobile users out of validation *and* activation.
    ActivationConfig::defaultDeviceIdResolver(),                                     // binds
    std::make_shared<moonbase::juce_integration::legacy_juce_device_id_resolver>()); // still accepted
```

New activations bind the spec id, existing licenses keep working, and the fleet
migrates as devices naturally re-activate. Drop the wrapper in a later release to
finish the migration.

Because `getUniqueDeviceID()` is JUCE's own derivation rather than a published
format, the historical resolver only vouches for a binding if the plugin still
ships the JUCE version that created it, so do not combine this upgrade with a JUCE
major bump.

See [`docs/juce-module.md`](../../docs/juce-module.md#migrating-an-already-shipped-plugin)
for the details, and [Migrating from 3.x](../../docs/migration-3x.md) for the
other options.
