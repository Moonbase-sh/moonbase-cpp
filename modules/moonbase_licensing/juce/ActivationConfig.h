#pragma once

// Everything needed to wire up + brand an activation flow. The connection
// fields configure the Moonbase SDK; the branding fields drive the built-in UI
// (the Solstice design's product name, accent, palette, typefaces, trial copy,
// co-brand badge).

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#if defined(__APPLE__)
 #include <TargetConditionals.h> // TARGET_OS_IPHONE, for the iOS resolver default
#endif

#include <moonbase/moonbase.hpp>

#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "ActivationTheme.h"
#include "JuceMetadata.h"
// Named by resolvedDeviceIdResolver(). Included here rather than relied on from
// the module umbrella so this header stays usable on its own.
#include "juce_client_device_id_resolver.h"
#include "legacy_juce_device_id_resolver.h"

// Normally defined by the module umbrella header; fall back so this header is
// self-contained if included on its own.
#ifndef MOONBASE_LICENSING_VERSION
 #define MOONBASE_LICENSING_VERSION "0.0.0"
#endif

namespace moonbase::juce_integration {

struct TrialFeature
{
    juce::String label;
    bool included = true; // true -> green check, false -> dimmed cross
};

// Merchant-overridable UI copy. Leave any field empty to use the built-in
// default (several interpolate productName / manufacturerName). Override only what
// you want to change, e.g. config.strings.welcomeBody = "...".
struct ActivationStrings
{
    juce::String welcomeTitle;     // default: "Activate {productName}"
    juce::String welcomeBody;      // default: "Unlock the full plugin through your {manufacturerName} account."
    juce::String activateOnline;   // default: "Activate online"
    juce::String activateOffline;  // default: "No internet? Activate offline"

    // Shown on the welcome screen instead of welcomeTitle / welcomeBody when the
    // plugin has lost its license, one pair per LockReason, so the customer
    // learns why it locked.
    juce::String deactivatedTitle;       // default: "Deactivated on this computer"
    juce::String deactivatedBody;        // default: "{productName} no longer has an active license here. Activate it again to keep using it."
    juce::String licenseExpiredTitle;    // default: "Your license has expired"
    juce::String licenseExpiredBody;     // default: "Renew your {productName} license in your {manufacturerName} account, then activate it again."
    juce::String licenseInvalidTitle;    // default: "Your license is no longer valid"
    juce::String licenseInvalidBody;     // default: "{manufacturerName} no longer accepts this license on this computer. Activate again, or contact {manufacturerName} if this seems wrong."
    juce::String licenseUnverifiedTitle; // default: "Couldn't verify your license"
    juce::String licenseUnverifiedBody;  // default: "{productName} has gone too long without checking its license online. Connect to the internet and activate again."

    // The NotCovered screen, for a license that doesn't cover this version of
    // the app. The defaults name the version and say what the license covers.
    juce::String notCoveredTitle; // default: "Version {appVersion} needs an upgrade"
    juce::String notCoveredBody;  // default, e.g.: "Your updates ended on 1 Jun 2026. Your license covers releases up to 2.3.0."
};

// Why the plugin lost its license, so a screen can say so. Read it from
// ActivationController::lockReason(); the built-in welcome screen shows the
// matching ActivationStrings copy.
enum class LockReason
{
    None,        // licensed, or nothing to explain (never activated here)
    Deactivated, // deactivated or forgotten on this computer, here or in another instance
    Expired,     // the license reached its end date (a trial also gets the Expired screen)
    Invalid,     // Moonbase no longer accepts it: revoked, or bound to another device
    Unverified,  // it couldn't be checked online within onlineGracePeriod, or swapped for one the
                 // app's keys can check; it stays stored
    NotCovered,  // it doesn't cover this version of the app; it stays stored (see ActivationController::notCovered())
};

struct ActivationConfig
{
    //== Connection (Moonbase SDK) =============================================
    juce::String endpoint;       // e.g. "https://your-tenant.moonbase.sh"
    juce::String productId;      // e.g. "your-product"
    juce::String publicKey;      // RSA public key (PEM or base64 DER); optional with keySet (below)
    juce::String accountId;      // optional issuer pin
    juce::String applicationVersion;

    // An extra User-Agent segment identifying the layer built on top of this
    // module: a framework, a wrapper, a white-label host, e.g. "HISE/4.1.0".
    // Appended after the module's own "moonbase-juce/<version> (...)" segment,
    // never in place of it, so support and analytics still see which module
    // version ran underneath. Sent on every request (not gated by analytics).
    //
    // Append rather than assign, so a stack of layers each keeps its mark:
    //   config.clientInfo << " MyWrapper/2.0";
    //
    // Use product tokens ("Name/Version", optional "(comment)") and keep it
    // ASCII. Control characters are stripped and the segment is capped before it
    // reaches the header. Read once, when the controller is constructed.
    juce::String clientInfo;

    //== Validation / network tuning ==========================================
    // How long a license stays valid offline since its last successful online
    // validation before it is treated as stale (and the app locks). Default 7 days.
    std::chrono::seconds onlineGracePeriod{std::chrono::hours(24 * 7)};

    // Minimum time between online validation calls. Within this window a
    // validation returns the cached license with no network round trip, so this
    // is the effective "how often we re-check online" cadence. Default 5 minutes.
    // (controller().refreshLicense(force=true) bypasses it.)
    std::chrono::seconds onlineCheckInterval{std::chrono::minutes(5)};

    // HTTP timeouts for activation / validation requests (they run on background
    // threads, so these never block the UI). Defaults: 10s connect, 30s request.
    std::chrono::milliseconds httpConnectTimeout{std::chrono::seconds(10)};
    std::chrono::milliseconds httpRequestTimeout{std::chrono::seconds(30)};

    // Whether activating and validating also takes a seat of each add-on (a
    // sub-product the merchant includes in this product's license) that the
    // customer owns, so the license reports it. On by default. Turn it off to
    // take seats yourself with controller().activateSubProduct(); the add-ons
    // screen (showAddOns) then offers "Activate" for each one owned.
    bool autoActivateSubProducts = true;

    // Where the validated license is persisted. Defaults to a per-user app-data
    // file under "<manufacturer>/<product>/license.mb" when left empty
    // (see resolvedLicenseFile()).
    juce::File licenseFile;

    //== Branding / UI =========================================================
    juce::String productName;       // defaults to JucePlugin_Name (see resolvedProductName())
    juce::String manufacturerName;  // defaults to JucePlugin_Manufacturer; shown under the product name
    juce::Colour accent = juce::Colour(0xff186cdc);        // Moonbase blue

    // Every other colour in the UI, one token per role, and optional typefaces
    // for its three font roles (heading / body / mono). Both default to the
    // built-in design, so override only what you want to change:
    //
    //   config.palette.backgroundTop = juce::Colour(0xff1a1512);
    //   config.fonts.body = juce::Typeface::createSystemTypefaceFor(...);
    //
    // See ActivationTheme.h for the full token list. Read once, when the
    // ActivationComponent is constructed.
    ActivationPalette palette;
    ActivationFonts fonts;

    // Where the customer exchanges their machine file for a license file during
    // offline activation. Defaults to "{endpoint}/activate" when left unset.
    juce::URL activationUrl;

    bool showMoonbaseBadge = true;
    bool enableOffline = true;     // show the offline activation flow
    bool reduceMotion = false;     // skip transitions, the success pop, the appear animation and the glow
                                   // (a11y + snapshot tests); the activating spinner still turns
    bool overlayBackdrop = false;  // dim the host behind the panel (modal over a plugin) instead of a full opaque backdrop
    int trialLengthDays = 14;      // trial length shown on the Trial / Expired screens (Moonbase sets the real length);
                                   // unused for an endless trial, whose token has no expiry

    // Present the overlay (ActivationComponent::appear()) whenever the plugin is
    // locked: when it opens without a license, and whenever the license is lost
    // while it is open (expired, revoked, or deactivated here or in another
    // instance). Set false to decide yourself, from onActivationChanged.
    bool autoPresentOnLock = true;

    // Add an "Add-ons" row to the license view, opening a screen that lists the
    // product's add-ons with what the customer can do with each: try it, buy it,
    // or activate it on this computer. Off by default; turn it on when the
    // product has add-ons. The add-ons a license includes unlock either way:
    // read them with controller().hasSubProduct().
    bool showAddOns = false;

    // When a validated license reports a newer released version than
    // applicationVersion (the p:rel claim), show the "Update available" screen and
    // offer an in-app download of the new installer. Set false to never prompt.
    bool enableUpdatePrompt = true;

    // Automatically present the update screen when the plugin opens with an
    // available (non-skipped) update. Set false to surface updates only via the
    // "Update available" badge in the license view (no automatic pop on open).
    bool autoPresentUpdate = true;

    // Where the downloaded installer is saved. Defaults to the user's Downloads
    // folder (falling back to the temp directory) when left empty; see
    // resolvedDownloadDirectory().
    juce::File downloadDirectory;

    //==============================================================================
    // Device identity.

    // Overrides how this machine is identified to Moonbase. Leave null for the
    // default moonbase::moonbase_device_id_resolver, which implements the
    // cross-SDK device fingerprint spec, so a license activated in a web or
    // Electron app built on @moonbase.sh/licensing validates here too.
    //
    // Set it to a moonbase::migrating_device_id_resolver when upgrading a plugin
    // that already has activated users: the device id changed in 4.0.0, so
    // without one every existing install must re-activate, which consumes a fresh
    // activation seat and resets any device-scoped trial. See docs/migration-3x.md.
    //
    // Left null with juceClientLicenseFile set, the default also accepts the id
    // the moonbase_JUCEClient module bound (see resolvedDeviceIdResolver()).
    std::shared_ptr<moonbase::device_id_resolver> deviceIdResolver;

    // Accept a deliberately weaker device id (a hash of the host name, stamped
    // mbd2n_) on machines with no readable hardware identity, instead of failing
    // activation with moonbase::insufficient_device_identity_error.
    //
    // Off by default, because a host name is user-renameable, frequently
    // duplicated across imaged machines, and regenerated on every container
    // start. Ignored when deviceIdResolver is set.
    bool allowDeviceNameFallback = false;

    // Optional override for the device name shown on the activation screen (the
    // "<name>  ·  <platform>" chip). When empty, the resolver's own label is
    // used: the OS host name, with a trailing ".local" removed on macOS.
    juce::String deviceName;

    // Product / manufacturer brand mark shown in the header lockup. When unset,
    // a generated sun mark in the accent colour is drawn. Provide a vector
    // Drawable for crispness, e.g. from SVG text:
    //   config.logo = juce::Drawable::createFromSVGString(svg);   // JUCE 9
    //   config.logo = juce::Drawable::createFromSVG(*xml);        // JUCE 6 to 8
    std::shared_ptr<juce::Drawable> logo;

    // Optional UI copy overrides (see ActivationStrings).
    ActivationStrings strings;

    // Optional feature list shown on the trial screen (included vs. excluded).
    std::vector<TrialFeature> trialFeatures;

    // Optional sink for diagnostic detail (the underlying error behind the
    // friendly UI text). Wire it to juce::Logger, a file, or your telemetry to
    // debug activation issues in the field. Invoked on the message thread.
    std::function<void(const juce::String& message)> onDiagnostic;

    // Opens the browser link for online activation. Leave it empty for the
    // system's default browser, or route the link through your own UI where the
    // plugin can't launch one itself. Return false when the link couldn't be
    // opened: the controller reports that to onDiagnostic and sets
    // browserOpenFailed(), the built-in screen asks the user to copy the link,
    // and controller().pendingBrowserUrl() has it for a custom UI to show or copy.
    // Invoked on the message thread.
    std::function<bool(const juce::URL& url)> openBrowser;

    //== Telemetry / analytics =================================================
    // Off by default. Set analytics.enabled = true to attach JUCE system/host
    // metadata (OS, CPU, JUCE version, DAW host, plugin format, ...) to every
    // activation + validation request. See JuceMetadata.h / AnalyticsOptions.
    AnalyticsOptions analytics;

    // Extra metadata sent with every request. Merged first, so these win over
    // the auto-collected analytics keys on a collision.
    std::map<std::string, std::string> metadata;

    // Last-word hook to add or rewrite metadata programmatically (e.g. a build
    // channel, an A/B cohort). Receives the assembled map; runs after the
    // static metadata + analytics capture.
    std::function<void(std::map<std::string, std::string>&)> onCollectMetadata;

    //== License migration =====================================================
    // Moving from another licensing system: returns the license it left on this
    // computer (a license key, or the contents of its license file, as UTF-8
    // text), or an empty string when there is none. While no license is stored
    // here, start() exchanges it through Moonbase's license migration for a
    // license of this module's own, so the customer doesn't activate again:
    // Moonbase has the validation endpoint you set up for it check the license,
    // then activates this computer for the customer it names.
    //
    // A migration that fails is tried again by the next process to load the
    // plugin, such as the host's next session, rather than by every instance in
    // this one. None is tried once this module has removed a license of its own
    // (the customer deactivated here, say), which migrating would bring back.
    // Called on a background thread. See docs/license-migration.md.
    //
    // After the fields above it, so a config initialized positionally still
    // compiles.
    std::function<juce::String()> findLicenseToMigrate;

    //== Key set ===============================================================
    // Your account's license keys as a JWK Set: the JSON that
    // https://<account-id>.moonbase.sh/api/key/jwks/licenses serves. Set it in place
    // of publicKey or beside it. Licenses keep validating when the account moves
    // to another key, ML-DSA-65-ES384 and ML-DSA-44-ES256 tokens verify as well as
    // RS256 ones, and Moonbase is told which keys the app holds (see
    // moonbase::licensing_options::key_set).
    //
    // After the fields above it, so a config initialized positionally still
    // compiles.
    juce::String keySet;

    // Moving from the moonbase_JUCEClient module: the license file it kept, the
    // licenseFileLocation in its moonbase_api_config.json under the user's
    // application data folder. While no license is stored here, start() has
    // Moonbase convert that one into a license of this module's own, as a
    // migration does, and before trying findLicenseToMigrate. Unlike a migration,
    // a conversion Moonbase refuses (the license was revoked, say) is never
    // tried again. When it is the same file as licenseFile, the converted
    // license replaces it; otherwise it is only read.
    //
    // Only a license bound to this computer converts: to a device id
    // deviceIdResolver returns or accepts. Left unset, it binds the default id and
    // accepts the one the old module bound, so each device moves to the default
    // id as its license converts (see resolvedDeviceIdResolver()). To keep binding
    // the old id instead, set it to a juce_client_device_id_resolver. See
    // docs/migration-juceclient.md.
    //
    // Last, so a config initialized positionally still compiles.
    juce::File juceClientLicenseFile;

    //== Resolved display names ================================================
    // The product / manufacturer shown throughout the UI and used for the
    // default license path. Prefer the explicit config field; otherwise fall
    // back to the JUCE plugin macros (so a plugin target "just works" without
    // duplicating its name here), then to a neutral default. Route every
    // display-name read through these so branding stays consistent everywhere.
    [[nodiscard]] juce::String resolvedProductName() const
    {
        if (productName.isNotEmpty())
            return productName;
       #if defined (JucePlugin_Name)
        return JucePlugin_Name;
       #else
        return "Your Plugin";
       #endif
    }
    [[nodiscard]] juce::String resolvedManufacturerName() const
    {
        if (manufacturerName.isNotEmpty())
            return manufacturerName;
       #if defined (JucePlugin_Manufacturer)
        return JucePlugin_Manufacturer;
       #else
        return {};
       #endif
    }
    // The running app version compared against the license's released-version
    // claim. Mirrors the resolution in toLicensingOptions(): explicit config, then
    // the JUCE plugin macro. Empty when neither is set (no update prompt then).
    [[nodiscard]] juce::String resolvedApplicationVersion() const
    {
        if (applicationVersion.isNotEmpty())
            return applicationVersion;
       #if defined (JucePlugin_VersionString)
        return JucePlugin_VersionString;
       #else
        return {};
       #endif
    }

    //== Resolved UI copy (override-or-default) ================================
    [[nodiscard]] juce::String brandAccountName() const
    {
        const auto manufacturer = resolvedManufacturerName();
        return manufacturer.isNotEmpty() ? manufacturer : juce::String("Moonbase");
    }
    [[nodiscard]] juce::String welcomeTitleText() const
    {
        return strings.welcomeTitle.isNotEmpty() ? strings.welcomeTitle
                                                  : juce::String("Activate ") + resolvedProductName();
    }
    [[nodiscard]] juce::String welcomeBodyText() const
    {
        if (strings.welcomeBody.isNotEmpty())
            return strings.welcomeBody;
        return "Unlock the full plugin through your " + brandAccountName() + " account.";
    }
    [[nodiscard]] juce::String activateOnlineText() const
    {
        return strings.activateOnline.isNotEmpty() ? strings.activateOnline
                                                   : juce::String("Activate online");
    }
    [[nodiscard]] juce::String activateOfflineText() const
    {
        return strings.activateOffline.isNotEmpty() ? strings.activateOffline
                                                    : juce::String("No internet? Activate offline");
    }
    // The welcome screen's title and body while locked for `reason`; empty for
    // LockReason::None, where the regular welcome copy applies.
    [[nodiscard]] juce::String lockTitleText(LockReason reason) const
    {
        const auto pick = [](const juce::String& custom, const char* fallback)
        { return custom.isNotEmpty() ? custom : juce::String(fallback); };
        switch (reason)
        {
            case LockReason::Deactivated: return pick(strings.deactivatedTitle, "Deactivated on this computer");
            case LockReason::Expired:     return pick(strings.licenseExpiredTitle, "Your license has expired");
            case LockReason::Invalid:     return pick(strings.licenseInvalidTitle, "Your license is no longer valid");
            case LockReason::Unverified:  return pick(strings.licenseUnverifiedTitle, "Couldn't verify your license");
            case LockReason::NotCovered:  return notCoveredTitleText({});
            case LockReason::None:        break;
        }
        return {};
    }
    [[nodiscard]] juce::String lockBodyText(LockReason reason) const
    {
        const auto product = resolvedProductName();
        const auto account = brandAccountName();
        switch (reason)
        {
            case LockReason::Deactivated:
                return strings.deactivatedBody.isNotEmpty()
                           ? strings.deactivatedBody
                           : product + " no longer has an active license here. Activate it again to keep using it.";
            case LockReason::Expired:
                return strings.licenseExpiredBody.isNotEmpty()
                           ? strings.licenseExpiredBody
                           : "Renew your " + product + " license in your " + account
                                 + " account, then activate it again.";
            case LockReason::Invalid:
                return strings.licenseInvalidBody.isNotEmpty()
                           ? strings.licenseInvalidBody
                           : account + " no longer accepts this license on this computer. Activate again, or contact "
                                 + account + " if this seems wrong.";
            case LockReason::Unverified:
                return strings.licenseUnverifiedBody.isNotEmpty()
                           ? strings.licenseUnverifiedBody
                           : product + " has gone too long without checking its license online. "
                                       "Connect to the internet and activate again.";
            case LockReason::NotCovered:
                return notCoveredBodyText(std::nullopt);
            case LockReason::None:
                break;
        }
        return {};
    }

    // The NotCovered screen's title, naming the version that isn't covered
    // (MAJOR.MINOR.PATCH, or empty when unknown).
    [[nodiscard]] juce::String notCoveredTitleText(const juce::String& appVersion) const
    {
        if (strings.notCoveredTitle.isNotEmpty())
            return strings.notCoveredTitle;
        return appVersion.isNotEmpty() ? "Version " + appVersion + " needs an upgrade"
                                       : juce::String("This version needs an upgrade");
    }

    // The NotCovered screen's body: what the license that doesn't cover this
    // version does cover (see releaseAccessText).
    [[nodiscard]] juce::String notCoveredBodyText(
        const std::optional<moonbase::license_release_access>& access,
        std::chrono::system_clock::time_point now = std::chrono::system_clock::now()) const
    {
        if (strings.notCoveredBody.isNotEmpty())
            return strings.notCoveredBody;
        const auto covers = releaseAccessText(access, now);
        return covers.isNotEmpty() ? covers
                                   : "Your " + resolvedProductName() + " license doesn't cover this version.";
    }

    // What a license that covers only some versions covers, in a sentence or
    // two, judged at `now`: "Your updates ended on 1 Jun 2026. Your license
    // covers releases up to 2.3.0." Empty when there is nothing to say.
    [[nodiscard]] static juce::String releaseAccessText(
        const std::optional<moonbase::license_release_access>& access,
        std::chrono::system_clock::time_point now = std::chrono::system_clock::now())
    {
        if (! access)
            return {};

        juce::StringArray sentences;
        if (access->updates_until && *access->updates_until < now)
        {
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                access->updates_until->time_since_epoch()).count();
            sentences.add("Your updates ended on " + juce::Time((juce::int64) ms).toString(true, false) + ".");
        }

        juce::StringArray covers;
        if (access->up_to_major)
            covers.add("versions up to " + juce::String(*access->up_to_major) + ".x");
        if (access->up_to_version)
            covers.add("releases up to " + juce::String(*access->up_to_version));
        if (! covers.isEmpty())
            sentences.add("Your license covers " + covers.joinIntoString(" and ") + ".");

        return sentences.joinIntoString(" ");
    }

    [[nodiscard]] juce::URL activationUrlResolved() const
    {
        if (activationUrl.toString(false).isNotEmpty())
            return activationUrl;
        return juce::URL(endpoint.trimCharactersAtEnd("/") + "/activate");
    }
    [[nodiscard]] juce::String activationUrlDisplay() const
    {
        // Host + path without the scheme, e.g. "your-tenant.moonbase.sh/activate".
        return activationUrlResolved().toString(false).fromFirstOccurrenceOf("://", false, false);
    }

    //== Helpers ===============================================================
    // Returns an empty string when the connection fields are well-formed, or a
    // human-readable reason when they're not. The controller surfaces this as an
    // Error state rather than constructing the SDK with a broken configuration.
    [[nodiscard]] juce::String validate() const
    {
        if (endpoint.trim().isEmpty())
            return "No activation endpoint configured (set config.endpoint).";
        if (! endpoint.trim().startsWithIgnoreCase("http"))
            return "Activation endpoint must be an http(s) URL (set config.endpoint).";
        if (productId.trim().isEmpty())
            return "No product id configured (set config.productId).";
        if (publicKey.trim().isEmpty() && keySet.trim().isEmpty())
            return "No public key or key set configured (set config.publicKey or config.keySet).";
        return {};
    }

    [[nodiscard]] juce::File resolvedLicenseFile() const
    {
        if (licenseFile != juce::File())
            return licenseFile;

        const auto resolvedManufacturer = resolvedManufacturerName();
        const auto manufacturer = resolvedManufacturer.isNotEmpty() ? resolvedManufacturer : juce::String("Moonbase");
        const auto product = resolvedProductName();
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile(manufacturer)
            .getChildFile(product)
            .getChildFile("license.mb");
    }

    [[nodiscard]] juce::File resolvedDownloadDirectory() const
    {
        if (downloadDirectory != juce::File())
            return downloadDirectory;

        auto downloads = juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                             .getChildFile("Downloads");
        if (downloads.isDirectory())
            return downloads;
        return juce::File::getSpecialLocation(juce::File::tempDirectory);
    }

    // What the module reports as the client in the User-Agent: its own segment
    // (module version + JUCE version + OS, for support and analytics), then the
    // consumer's clientInfo when set. The base client prefixes
    // "moonbase-cpp/<version>", so the wire value reads outermost-last:
    //
    //   moonbase-cpp/4.3.1 moonbase-juce/4.3.1 (JUCE v8.0.4; macOS 15.2) HISE/4.1.0
    //
    // Trim-and-skip only: the SDK strips control characters and caps the length
    // when it builds the header, so the character policy lives in one place.
    [[nodiscard]] juce::String resolvedClientInfo() const
    {
        juce::String resolved;
        resolved << "moonbase-juce/" << MOONBASE_LICENSING_VERSION
                 << " (" << juce::SystemStats::getJUCEVersion()
                 << "; " << juce::SystemStats::getOperatingSystemName() << ")";

        const auto consumer = clientInfo.trim();
        if (consumer.isNotEmpty())
            resolved << " " << consumer;

        return resolved;
    }

    // The resolver the controller will use.
    [[nodiscard]] std::shared_ptr<moonbase::device_id_resolver> resolvedDeviceIdResolver() const
    {
        if (deviceIdResolver != nullptr)
            return deviceIdResolver;

        auto resolver = defaultDeviceIdResolver(allowDeviceNameFallback);

        // Moving from moonbase_JUCEClient: bind the default id, and keep accepting
        // the one that module bound, so its licenses convert, moving each device
        // to the default id, and the offline ones, which stay on the old id, keep
        // validating. Not on Android, where getUniqueDeviceID() is the same on
        // every device, nor on a JUCE without it, where nothing was bound with it.
#if ! JUCE_ANDROID
        if (juceClientLicenseFile != juce::File() && juce_client_device_id_resolver::is_available)
            return std::make_shared<moonbase::migrating_device_id_resolver>(
                std::move(resolver), std::make_shared<juce_client_device_id_resolver>());
#endif

        return resolver;
    }

    /// The resolver this platform gets when `deviceIdResolver` is left unset.
    ///
    /// Always moonbase::moonbase_device_id_resolver: the core SDK reads every
    /// platform natively, including identifierForVendor on iOS and ANDROID_ID on
    /// Android, so there is nothing JUCE-specific to substitute. On the scoped
    /// platforms it produces an `mbd2s_` id; everywhere else the cross-SDK
    /// hardware id.
    ///
    /// Static and public because a migrating configuration must wrap *this*, so it
    /// keeps whatever the platform default is instead of hard-coding one:
    ///
    /// \code
    /// config.deviceIdResolver = std::make_shared<moonbase::migrating_device_id_resolver>(
    ///     ActivationConfig::defaultDeviceIdResolver(),
    ///     std::make_shared<legacy_juce_device_id_resolver>());
    /// \endcode
    [[nodiscard]] static std::shared_ptr<moonbase::device_id_resolver> defaultDeviceIdResolver(
        bool allowHostNameFallback = false)
    {
        moonbase::moonbase_device_id_resolver_options options;
        // Ignored on iOS and Android: build_fingerprint_material refuses the
        // host-name fallback there, where the name is the same on every device.
        options.fallback = allowHostNameFallback
            ? moonbase::device_id_fallback::device_name
            : moonbase::device_id_fallback::none;
        return std::make_shared<moonbase::moonbase_device_id_resolver>(std::move(options));
    }

    // Platforms whose only device identifier is scoped, so the default resolver is
    // a scoped one rather than the cross-SDK hardware fingerprint. Exposed so a
    // consumer (and the module's tests) can reason about which default they get
    // without duplicating the platform test.
    // True on a real iOS/tvOS/watchOS device, and on an unmodified iOS app running
    // on Apple silicon. Deliberately NOT Mac Catalyst: TARGET_OS_IPHONE is 1 there
    // too, but a Catalyst build runs on macOS and can read IOKit, so it takes the
    // cross-SDK hardware identity. See platform_tag() in fingerprint_spec.hpp.
    static constexpr bool isMobileApple =
#if defined(__APPLE__) && TARGET_OS_IPHONE && !TARGET_OS_MACCATALYST
        true;
#else
        false;
#endif

    static constexpr bool isAndroid =
#if defined(__ANDROID__) || JUCE_ANDROID
        true;
#else
        false;
#endif

    /// True where the device id is scoped, and therefore not cross-SDK comparable.
    static constexpr bool hasScopedIdentityOnly = isMobileApple || isAndroid;

    [[nodiscard]] moonbase::licensing_options toLicensingOptions() const
    {
        moonbase::licensing_options options;
        options.endpoint = endpoint.toStdString();
        options.product_id = productId.toStdString();
        options.public_key = publicKey.toStdString();
        if (keySet.trim().isNotEmpty())
            options.key_set = keySet.toStdString();
        if (accountId.isNotEmpty())
            options.account_id = accountId.toStdString();
        if (applicationVersion.isNotEmpty())
            options.application_version = applicationVersion.toStdString();
       #if defined (JucePlugin_VersionString)
        else
            options.application_version = JucePlugin_VersionString; // a plugin has no JUCEApplication to read it from
       #endif

        // Identify this client as the JUCE module, plus whatever a higher-level
        // integration appended (see resolvedClientInfo()).
        options.client_info = resolvedClientInfo().toStdString();

        options.auto_activate_sub_products = autoActivateSubProducts;
        options.online_validation_grace_period = onlineGracePeriod;
        options.online_validation_min_interval = onlineCheckInterval;
        options.http_connect_timeout = httpConnectTimeout;
        options.http_request_timeout = httpRequestTimeout;

        // Explicit metadata first (so it wins on key collisions), then the
        // opt-in JUCE analytics capture, then the caller's last-word hook.
        for (const auto& entry : metadata)
            options.metadata.emplace(entry.first, entry.second);
        if (analytics.enabled)
            applyJuceMetadata(options, analytics);
        if (onCollectMetadata)
            onCollectMetadata(options.metadata);

        return options;
    }
};

} // namespace moonbase::juce_integration
