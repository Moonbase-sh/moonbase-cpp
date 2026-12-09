#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "moonbase/device_id_resolver.hpp"
#include "moonbase/licensing.hpp"

#include "test_helpers.hpp"

using namespace moonbase;

namespace {

struct facade_fixture {
    moonbase::tests::generated_key key = moonbase::tests::generate_key();
    std::shared_ptr<static_device_id_resolver> fingerprints =
        std::make_shared<static_device_id_resolver>("Test Device", "device-id");
    std::shared_ptr<moonbase::tests::recording_transport> transport =
        std::make_shared<moonbase::tests::recording_transport>();
    licensing instance;

    explicit facade_fixture(licensing_options options = {})
        : instance(prepare(std::move(options)), nullptr, fingerprints, transport)
    {
    }

    licensing_options prepare(licensing_options options)
    {
        if (options.endpoint.empty()) {
            options.endpoint = "https://demo.moonbase.sh";
        }
        if (options.product_id.empty()) {
            options.product_id = "demo-app";
        }
        if (options.public_key.empty()) {
            options.public_key = key.public_pem;
        }
        if (!options.account_id) {
            options.account_id = "tenant-1";
        }
        return options;
    }

    std::string make_token(nlohmann::json claims)
    {
        return moonbase::tests::make_token(key.key.get(), std::move(claims));
    }
};

} // namespace

TEST_CASE("validate_token_online skips API call within the min interval")
{
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims();
    claims["validated"] = moonbase::tests::now_seconds() - 30; // well under default 5 min
    const auto token = fixture.make_token(claims);

    const auto result = fixture.instance.validate_token_online(token);

    CHECK(result.id == "license-123");
    CHECK(fixture.transport->requests.empty());
}

TEST_CASE("validate_token_online calls API after the min interval and returns refreshed license")
{
    facade_fixture fixture;
    auto stale = moonbase::tests::default_claims();
    stale["validated"] = moonbase::tests::now_seconds() - (10 * 60); // 10 min > 5 min default
    const auto stale_token = fixture.make_token(stale);

    auto refreshed = moonbase::tests::default_claims();
    refreshed["validated"] = moonbase::tests::now_seconds();
    const auto refreshed_token = fixture.make_token(refreshed);
    fixture.transport->responses.push_back(http_response{200, {}, refreshed_token});

    const auto result = fixture.instance.validate_token_online(stale_token);

    CHECK(result.token == refreshed_token);
    REQUIRE(fixture.transport->requests.size() == 1);
    CHECK(fixture.transport->requests.front().url.find("/api/client/licenses/demo-app/validate") != std::string::npos);
}

TEST_CASE("validate_token_online tolerates transport failures within the grace period")
{
    facade_fixture fixture;
    auto stale = moonbase::tests::default_claims();
    stale["validated"] = moonbase::tests::now_seconds() - (10 * 60);
    const auto stale_token = fixture.make_token(stale);
    // No queued responses → recording_transport throws std::runtime_error.

    const auto result = fixture.instance.validate_token_online(stale_token);

    CHECK(result.id == "license-123");
    CHECK(result.token == stale_token);
    CHECK(fixture.transport->requests.size() == 1);
}

TEST_CASE("validate_token_online fails when transport fails and grace has elapsed")
{
    licensing_options options;
    options.online_validation_grace_period = std::chrono::seconds(60);
    options.online_validation_min_interval = std::chrono::seconds(10);
    facade_fixture fixture(options);

    auto stale = moonbase::tests::default_claims();
    stale["validated"] = moonbase::tests::now_seconds() - (5 * 60); // 5 min > 60s grace
    const auto stale_token = fixture.make_token(stale);

    CHECK_THROWS_AS(
        (void)fixture.instance.validate_token_online(stale_token),
        std::exception);
}

TEST_CASE("validate_token_online propagates definitive license errors regardless of grace")
{
    licensing_options options;
    options.online_validation_grace_period = std::chrono::hours(24 * 365);
    facade_fixture fixture(options);

    auto stale = moonbase::tests::default_claims();
    stale["validated"] = moonbase::tests::now_seconds() - (10 * 60);
    const auto stale_token = fixture.make_token(stale);

    SUBCASE("invalid")
    {
        fixture.transport->responses.push_back(
            http_response{400, {}, R"({"title":"Invalid","detail":"bad"})"});
        CHECK_THROWS_AS(
            (void)fixture.instance.validate_token_online(stale_token),
            license_invalid_error);
    }

    SUBCASE("expired")
    {
        fixture.transport->responses.push_back(
            http_response{400, {}, R"({"errorType":"LicenseExpired","detail":"expired"})"});
        CHECK_THROWS_AS(
            (void)fixture.instance.validate_token_online(stale_token),
            license_expired_error);
    }
}

namespace {

const http_response store_closed_response{
    410,
    {},
    R"({"title":"Store closed","status":410,"detail":"This store has closed.","errorType":"StoreClosed"})"};

constexpr long long one_year = 365LL * 24 * 60 * 60;

} // namespace

TEST_CASE("a closed store's offline license replaces the online one and is never sent again")
{
    licensing_options options;
    options.online_validation_grace_period = std::chrono::hours(1);
    facade_fixture fixture(options);

    // Bought outright (no exp), and last checked a year ago.
    auto online = moonbase::tests::default_claims();
    online.erase("exp");
    online["validated"] = moonbase::tests::now_seconds() - one_year;
    const auto online_token = fixture.make_token(online);

    // What a closed store answers: the same license, offline, signed with its key.
    auto offline = online;
    offline["method"] = "Offline";
    offline["validated"] = moonbase::tests::now_seconds();
    offline.erase("p:rel");
    const auto offline_token = fixture.make_token(offline);
    fixture.transport->responses.push_back(http_response{200, {}, offline_token});

    const auto result = fixture.instance.validate_token_online(online_token);

    CHECK(result.method == activation_method::offline);
    CHECK(result.token == offline_token);
    CHECK_FALSE(result.expires_at.has_value());
    const auto stored = fixture.instance.store().load_local_license();
    REQUIRE(stored.has_value());
    CHECK(stored->token == offline_token);

    // From here on it is checked on the device alone.
    CHECK(fixture.instance.validate_token_online(offline_token).token == offline_token);
    // An instance still holding the online token picks up the stored offline one.
    CHECK(fixture.instance.validate_token_online(online_token).token == offline_token);
    CHECK(fixture.transport->requests.size() == 1);
}

TEST_CASE("a closed store's StoreClosed reads like being offline")
{
    licensing_options options;
    options.online_validation_grace_period = std::chrono::hours(1);
    facade_fixture fixture(options);

    SUBCASE("within the grace period, the license is kept")
    {
        auto claims = moonbase::tests::default_claims();
        claims["validated"] = moonbase::tests::now_seconds() - (10 * 60);
        const auto token = fixture.make_token(claims);
        fixture.transport->responses.push_back(store_closed_response);

        const auto result = fixture.instance.validate_token_online(token);

        CHECK(result.token == token);
        CHECK(fixture.transport->requests.size() == 1);
    }

    SUBCASE("past it, the closed store is reported, and nothing is relaxed")
    {
        auto claims = moonbase::tests::default_claims();
        claims["validated"] = moonbase::tests::now_seconds() - (2 * 60 * 60);
        const auto token = fixture.make_token(claims);
        fixture.transport->responses.push_back(store_closed_response);

        CHECK_THROWS_AS((void)fixture.instance.validate_token_online(token), store_closed_error);
    }
}

TEST_CASE("validate_token_online rides out what only looks like a verdict within grace")
{
    facade_fixture fixture;
    auto stale = moonbase::tests::default_claims();
    stale["validated"] = moonbase::tests::now_seconds() - (10 * 60);
    const auto stale_token = fixture.make_token(stale);

    SUBCASE("a 404 with no body")
    {
        fixture.transport->responses.push_back(http_response{404, {}, ""});
    }
    SUBCASE("a 404 ProblemDetails, which any ASP.NET service sends")
    {
        fixture.transport->responses.push_back(http_response{
            404,
            {},
            R"({"type":"https://tools.ietf.org/html/rfc9110#section-15.5.5","title":"Not Found","status":404})"});
    }
    SUBCASE("a captive portal's 200")
    {
        fixture.transport->responses.push_back(
            http_response{200, {}, "<html><body>Sign in to continue</body></html>"});
    }
    SUBCASE("rate limited")
    {
        fixture.transport->responses.push_back(http_response{429, {{"Retry-After", "60"}}, ""});
    }
    SUBCASE("an empty 500")
    {
        fixture.transport->responses.push_back(http_response{500, {}, ""});
    }

    const auto result = fixture.instance.validate_token_online(stale_token);
    CHECK(result.token == stale_token);
    CHECK(fixture.transport->requests.size() == 1);
}

TEST_CASE("validate_token_online never contacts the API for offline-activated tokens")
{
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims();
    claims["method"] = "Offline";
    claims["validated"] = moonbase::tests::now_seconds() - (24 * 60 * 60 * 365); // ancient
    const auto token = fixture.make_token(claims);

    const auto result = fixture.instance.validate_token_online(token);

    CHECK(result.method == activation_method::offline);
    CHECK(fixture.transport->requests.empty());
}

TEST_CASE("request_activation defaults to an online license")
{
    facade_fixture fixture;
    fixture.transport->responses.push_back(http_response{
        200,
        {},
        R"({"id":"request-123","request":"https://demo.moonbase.sh/api/client/activations/request-123","browser":"https://demo.moonbase.sh/activate?token=request-123"})"});

    const auto request = fixture.instance.request_activation();

    CHECK(request.method == activation_method::online);
    REQUIRE(fixture.transport->requests.size() == 1);
    CHECK(fixture.transport->requests.front().url.find("method=Online") != std::string::npos);
}

TEST_CASE("a browser activation requested as offline yields an offline license")
{
    facade_fixture fixture;
    fixture.transport->responses.push_back(http_response{
        200,
        {},
        R"({"id":"request-123","request":"https://demo.moonbase.sh/api/client/activations/request-123","browser":"https://demo.moonbase.sh/activate?token=request-123"})"});

    const auto request = fixture.instance.request_activation(activation_method::offline);

    CHECK(request.method == activation_method::offline);
    REQUIRE(fixture.transport->requests.size() == 1);
    CHECK(fixture.transport->requests.front().url.find("method=Offline") != std::string::npos);

    // The backend mints a token carrying method: Offline once the user finishes
    // in the browser. Polling is identical to the online flow.
    auto claims = moonbase::tests::default_claims();
    claims["method"] = "Offline";
    claims["validated"] = moonbase::tests::now_seconds() - (24 * 60 * 60 * 365); // ancient
    fixture.transport->responses.push_back(
        http_response{200, {}, fixture.make_token(claims)});

    const auto activated = fixture.instance.get_requested_activation(request);

    REQUIRE(activated.has_value());
    CHECK(activated->method == activation_method::offline);
    CHECK(fixture.transport->requests.size() == 2);

    // From here it behaves like any other offline license: validated locally
    // however stale it is, and never revocable.
    CHECK(fixture.instance.validate_token_online(activated->token).method ==
          activation_method::offline);
    CHECK_THROWS_AS(
        fixture.instance.revoke_activation(activated->token),
        operation_not_supported_error);
    CHECK(fixture.transport->requests.size() == 2); // neither call hit the API
}

namespace {

activation_request pending_activation()
{
    activation_request request;
    request.id = "request-123";
    request.request_url = "https://demo.moonbase.sh/api/client/activations/request-123";
    request.browser_url = "https://demo.moonbase.sh/activate?token=request-123";
    return request;
}

} // namespace

TEST_CASE("get_requested_activation skips polls inside the minimum interval")
{
    facade_fixture fixture;
    const auto request = pending_activation();
    fixture.transport->responses.push_back(http_response{204, {}, {}});

    CHECK_FALSE(fixture.instance.get_requested_activation(request).has_value());
    CHECK_FALSE(fixture.instance.get_requested_activation(request).has_value());
    CHECK_FALSE(fixture.instance.get_requested_activation(request).has_value());

    // Only the first poll reached the transport; the rest answered "not yet"
    // locally. Had they gone out, the empty response queue would have thrown.
    CHECK(fixture.transport->requests.size() == 1);
}

TEST_CASE("get_requested_activation polls again once the minimum interval has passed")
{
    facade_fixture fixture;
    const auto request = pending_activation();
    fixture.transport->responses.push_back(http_response{204, {}, {}});
    fixture.transport->responses.push_back(
        http_response{200, {}, fixture.make_token(moonbase::tests::default_claims())});

    CHECK_FALSE(fixture.instance.get_requested_activation(request).has_value());
    std::this_thread::sleep_for(
        detail::activation_poll_min_interval + std::chrono::milliseconds(50));
    const auto activated = fixture.instance.get_requested_activation(request);

    REQUIRE(activated.has_value());
    CHECK(activated->id == "license-123");
    CHECK(fixture.transport->requests.size() == 2);
}

TEST_CASE("polling two requests in turn lets both reach the server")
{
    facade_fixture fixture;
    const auto first = pending_activation();
    auto second = pending_activation();
    second.id = "request-456";
    second.request_url = "https://demo.moonbase.sh/api/client/activations/request-456";

    // Each tick polls both requests back to back, in the same order. A single
    // floor for the whole client would let the first claim every tick and hold
    // the second back for good.
    fixture.transport->responses.push_back(http_response{204, {}, {}});
    fixture.transport->responses.push_back(http_response{204, {}, {}});
    CHECK_FALSE(fixture.instance.get_requested_activation(first).has_value());
    CHECK_FALSE(fixture.instance.get_requested_activation(second).has_value());
    CHECK(fixture.transport->requests.size() == 2);

    // Each request is still held to its own floor.
    CHECK_FALSE(fixture.instance.get_requested_activation(first).has_value());
    CHECK_FALSE(fixture.instance.get_requested_activation(second).has_value());
    CHECK(fixture.transport->requests.size() == 2);

    std::this_thread::sleep_for(
        detail::activation_poll_min_interval + std::chrono::milliseconds(50));
    fixture.transport->responses.push_back(http_response{204, {}, {}});
    fixture.transport->responses.push_back(
        http_response{200, {}, fixture.make_token(moonbase::tests::default_claims())});
    CHECK_FALSE(fixture.instance.get_requested_activation(first).has_value());
    const auto activated = fixture.instance.get_requested_activation(second);

    REQUIRE(activated.has_value());
    CHECK(activated->id == "license-123");
    REQUIRE(fixture.transport->requests.size() == 4);
    CHECK(fixture.transport->requests[3].url == second.request_url);
}

TEST_CASE("the activation poll floor also covers the client accessor")
{
    facade_fixture fixture;
    const auto request = pending_activation();
    fixture.transport->responses.push_back(http_response{204, {}, {}});

    CHECK_FALSE(fixture.instance.get_requested_activation(request).has_value());
    CHECK_FALSE(fixture.instance.client().get_requested_activation(request).has_value());
    CHECK(fixture.transport->requests.size() == 1);
}

TEST_CASE("a failed activation poll still counts against the interval")
{
    facade_fixture fixture;
    const auto request = pending_activation();
    // No queued response: the transport throws, as a dropped connection would.

    CHECK_THROWS((void)fixture.instance.get_requested_activation(request));
    CHECK_FALSE(fixture.instance.get_requested_activation(request).has_value());
    CHECK(fixture.transport->requests.size() == 1);
}

TEST_CASE("concurrent activation polls inside the interval send one request")
{
    facade_fixture fixture;
    const auto request = pending_activation();
    fixture.transport->responses.push_back(http_response{204, {}, {}});

    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i) {
        threads.emplace_back([&] { (void)fixture.instance.get_requested_activation(request); });
    }
    for (auto& thread : threads) {
        thread.join();
    }

    CHECK(fixture.transport->requests.size() == 1);
}

TEST_CASE("generate_device_token emits a base64 JSON descriptor of the device and product")
{
    facade_fixture fixture;

    const auto device_token = fixture.instance.generate_device_token();
    const auto json = nlohmann::json::parse(
        moonbase::detail::bytes_to_string(moonbase::detail::base64_decode(device_token)));

    CHECK(json.at("id").get<std::string>() == "device-id");
    CHECK(json.at("name").get<std::string>() == "Test Device");
    CHECK(json.at("productId").get<std::string>() == "demo-app");
    CHECK(json.at("format").get<std::string>() == "JWT");
    CHECK(json.at("client").get<std::string>() == "moonbase-cpp/" + moonbase::detail::version_string());
    // No application_version, and no key set to name keys from.
    CHECK_FALSE(json.contains("appVersion"));
    CHECK_FALSE(json.contains("signingKeys"));

    // No network involved when emitting the machine file.
    CHECK(fixture.transport->requests.empty());
}

TEST_CASE("generate_device_token says what the app says online")
{
    const auto read = [](const std::string& device_token) {
        return nlohmann::json::parse(
            moonbase::detail::bytes_to_string(moonbase::detail::base64_decode(device_token)));
    };
    const auto key = moonbase::tests::generate_key();
    const auto key_set = nlohmann::json{{"keys",
                                         {moonbase::tests::rsa_public_jwk(key.key.get(), "account-key"),
                                          moonbase::tests::rsa_public_jwk(key.key.get(), "two,keys"),
                                          moonbase::tests::rsa_public_jwk(key.key.get(), "rotated-key")}}};

    licensing_options options;
    options.target_platform = platform::windows;
    options.application_version = "1.2.3";
    options.client_info = "moonbase-juce/1.0.0 (JUCE v8.0.4; macOS 15.2)";
    options.key_set = key_set.dump();
    facade_fixture fixture(options);

    const auto json = read(fixture.instance.generate_device_token());
    CHECK(json.at("platform").get<std::string>() == "Windows");
    CHECK(json.at("appVersion").get<std::string>() == "1.2.3");
    // As the User-Agent, which Moonbase reads the SDK from.
    CHECK(json.at("client").get<std::string>()
          == moonbase::detail::default_headers(fixture.prepare(options)).at("User-Agent"));
    CHECK(json.at("client").get<std::string>()
          == "moonbase-cpp/" + moonbase::detail::version_string() + " moonbase-juce/1.0.0 (JUCE v8.0.4; macOS 15.2)");
    // The kids x-mb-signing-keys sends, so the license file comes back signed
    // with a key the app holds.
    CHECK(json.at("signingKeys").get<std::vector<std::string>>()
          == std::vector<std::string>{"account-key", "rotated-key"});

    SUBCASE("an unknown platform is left out")
    {
        options.target_platform = platform::unknown;
        facade_fixture unknown(options);
        CHECK_FALSE(read(unknown.instance.generate_device_token()).contains("platform"));
    }

    SUBCASE("client_info cut mid-character still makes valid JSON")
    {
        // sanitize_client_info caps at 256 bytes, which here ends inside the
        // two bytes of a U+00E9.
        options.client_info = std::string(255, 'a') + "\xC3\xA9";
        facade_fixture capped(options);
        const auto client = read(capped.instance.generate_device_token()).at("client").get<std::string>();
        CHECK(client == "moonbase-cpp/" + moonbase::detail::version_string() + " " + std::string(255, 'a')
                            + "\xEF\xBF\xBD");
    }
}

TEST_CASE("generate_device_token survives a device name that is not UTF-8")
{
    facade_fixture fixture;
    // "Björn-PC" as GetComputerNameExA returned it on a Western code page.
    const licensing instance(
        fixture.prepare({}),
        nullptr,
        std::make_shared<static_device_id_resolver>("Bj\xF6rn-PC", "device-id"),
        fixture.transport);

    const auto device_token = instance.generate_device_token();
    const auto json = nlohmann::json::parse(
        moonbase::detail::bytes_to_string(moonbase::detail::base64_decode(device_token)));

    CHECK(json.at("name").get<std::string>() == "Bj\xEF\xBF\xBDrn-PC");
    CHECK(json.at("id").get<std::string>() == "device-id");
}

TEST_CASE("generate_device_token refuses a device id that is not UTF-8")
{
    // The portal would issue a license for the repaired id, which this device's
    // resolver never returns, so the license file could never be read back here.
    facade_fixture fixture;
    const licensing instance(
        fixture.prepare({}),
        nullptr,
        std::make_shared<static_device_id_resolver>("Test Device", "id-\xF6"),
        fixture.transport);

    CHECK_THROWS_AS((void)instance.generate_device_token(), configuration_error);
}

TEST_CASE("read_offline_license accepts an offline token for this device")
{
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims();
    claims["method"] = "Offline";
    const auto token = fixture.make_token(claims);

    const auto result = fixture.instance.read_offline_license(token);

    CHECK(result.method == activation_method::offline);
    CHECK(result.issued_to.email == "jane@example.com");
    CHECK(fixture.transport->requests.empty());
}

TEST_CASE("read_offline_license rejects an online token")
{
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims();
    claims["method"] = "Online";
    const auto token = fixture.make_token(claims);

    CHECK_THROWS_AS(
        (void)fixture.instance.read_offline_license(token),
        license_invalid_error);
    CHECK(fixture.transport->requests.empty());
}

TEST_CASE("read_offline_license rejects a token issued for another device")
{
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims("other-device");
    claims["method"] = "Offline";
    const auto token = fixture.make_token(claims);

    CHECK_THROWS_AS(
        (void)fixture.instance.read_offline_license(token),
        license_invalid_error);
}

TEST_CASE("validate_token_local_allow_expired surfaces an expired offline license instead of throwing")
{
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims();
    claims["method"] = "Offline";
    claims["exp"] = moonbase::tests::now_seconds() - 10; // already expired
    const auto token = fixture.make_token(claims);

    // The strict path rejects it (this is what locks the plugin on load)...
    CHECK_THROWS_AS((void)fixture.instance.validate_token_local(token), license_expired_error);

    // ...but the allow-expired peek still reports it, so a caller can tell an
    // expired *offline* license (which can never be refreshed -> delete it)
    // apart from a refreshable online token or an untrusted token.
    const auto peek = fixture.instance.validate_token_local_allow_expired(token);
    CHECK(peek.method == activation_method::offline);
    REQUIRE(peek.expires_at.has_value());
    CHECK(*peek.expires_at < std::chrono::system_clock::now());
    CHECK(fixture.transport->requests.empty());
}

TEST_CASE("validate_token_online runs local validation before any HTTP call")
{
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims("other-device");
    claims["validated"] = moonbase::tests::now_seconds() - (10 * 60);
    const auto token = fixture.make_token(claims);

    CHECK_THROWS_AS(
        (void)fixture.instance.validate_token_online(token),
        license_invalid_error);
    CHECK(fixture.transport->requests.empty());
}

TEST_CASE("validate_token_online refuses to let min_interval extend past grace_period")
{
    licensing_options options;
    options.online_validation_grace_period = std::chrono::seconds(60);
    options.online_validation_min_interval = std::chrono::hours(1); // longer than grace
    facade_fixture fixture(options);

    auto stale = moonbase::tests::default_claims();
    stale["validated"] = moonbase::tests::now_seconds() - 120; // past grace, within throttle
    const auto stale_token = fixture.make_token(stale);
    // No queued response → recording_transport throws std::runtime_error.
    // With the throttle bypassing grace, the call would silently return the
    // stale local token. With the fix, it must attempt the API and propagate.
    CHECK_THROWS_AS(
        (void)fixture.instance.validate_token_online(stale_token),
        std::exception);
    CHECK(fixture.transport->requests.size() == 1);
}

TEST_CASE("validate_token_online honors a custom min interval")
{
    licensing_options options;
    options.online_validation_min_interval = std::chrono::seconds(1);
    facade_fixture fixture(options);

    auto claims = moonbase::tests::default_claims();
    claims["validated"] = moonbase::tests::now_seconds() - 30; // > 1s custom interval
    const auto token = fixture.make_token(claims);

    auto refreshed = moonbase::tests::default_claims();
    refreshed["validated"] = moonbase::tests::now_seconds();
    fixture.transport->responses.push_back(
        http_response{200, {}, fixture.make_token(refreshed)});

    (void)fixture.instance.validate_token_online(token);

    CHECK(fixture.transport->requests.size() == 1);
}

TEST_CASE("validate_token_online asks Moonbase when the last validation is ahead of the device clock")
{
    licensing_options options;
    options.online_validation_grace_period = std::chrono::hours(24 * 365);
    facade_fixture fixture(options);

    auto ahead = moonbase::tests::default_claims();
    ahead["validated"] = moonbase::tests::now_seconds() + (60 * 60); // the clock is an hour behind it
    const auto ahead_token = fixture.make_token(ahead);

    SUBCASE("Moonbase answers")
    {
        auto refreshed = moonbase::tests::default_claims();
        refreshed["validated"] = moonbase::tests::now_seconds();
        const auto refreshed_token = fixture.make_token(refreshed);
        fixture.transport->responses.push_back(http_response{200, {}, refreshed_token});

        CHECK(fixture.instance.validate_token_online(ahead_token).token == refreshed_token);
        CHECK(fixture.transport->requests.size() == 1);
    }

    SUBCASE("Moonbase can't be reached, and no grace period covers it")
    {
        // No queued response → recording_transport throws std::runtime_error.
        CHECK_THROWS_AS(
            (void)fixture.instance.validate_token_online(ahead_token),
            std::exception);
        CHECK(fixture.transport->requests.size() == 1);
    }
}

TEST_CASE("validate_token_online throttles a validation only a little ahead of the device clock")
{
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims();
    claims["validated"] = moonbase::tests::now_seconds() + 30; // Moonbase's clock runs a little ahead
    const auto token = fixture.make_token(claims);

    CHECK(fixture.instance.validate_token_online(token).token == token);
    CHECK(fixture.transport->requests.empty());
}

TEST_CASE("revoke_activation refuses offline tokens without contacting the API")
{
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims();
    claims["method"] = "Offline";
    const auto token = fixture.make_token(claims);

    CHECK_THROWS_AS(fixture.instance.revoke_activation(token),
                    operation_not_supported_error);
    CHECK(fixture.transport->requests.empty());
}

TEST_CASE("revoke_activation refuses trial tokens without contacting the API")
{
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims();
    claims["trial"] = true;
    const auto token = fixture.make_token(claims);

    CHECK_THROWS_AS(fixture.instance.revoke_activation(token),
                    operation_not_supported_error);
    CHECK(fixture.transport->requests.empty());
}

TEST_CASE("revoke_activation refuses a license only the seller can revoke, and keeps it")
{
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims();
    claims["revocable"] = false;
    const auto token = fixture.make_token(claims);
    fixture.instance.store().store_local_license(fixture.instance.validator().validate_token(token));

    try {
        fixture.instance.revoke_activation(token);
        FAIL("expected license_not_revocable_error");
    } catch (const license_not_revocable_error& ex) {
        CHECK(ex.type() == error_type::license_not_revocable);
        CHECK(std::string(ex.what()) == "Activations of this product can only be revoked by the seller");
    }
    CHECK(fixture.transport->requests.empty());
    REQUIRE(fixture.instance.store().load_local_license().has_value());
    CHECK(fixture.instance.store().load_local_license()->token == token);
}

TEST_CASE("a license an older release stored is judged by its token")
{
    // The stored copy has no revocable field, as an older release wrote it, but
    // its token says only the seller can revoke the license.
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims();
    claims["revocable"] = false;
    const auto token = fixture.make_token(claims);
    auto older = fixture.instance.validator().validate_token(token);
    older.revocable.reset();
    fixture.instance.store().store_local_license(older);

    const auto stored = fixture.instance.store().load_local_license();
    REQUIRE(stored.has_value());
    CHECK_FALSE(stored->revocable.has_value());

    // Read from the token, as the docs show and as revoke_activation reads it.
    CHECK_FALSE(is_revocable(fixture.instance.validate_token_local_allow_expired(stored->token)));
    CHECK_THROWS_AS(fixture.instance.revoke_activation(stored->token), license_not_revocable_error);
    CHECK(fixture.transport->requests.empty());
}

TEST_CASE("revoke_activation refuses an aged-out license only the seller can revoke")
{
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims();
    claims["exp"] = moonbase::tests::now_seconds() - 60;
    claims["revocable"] = false;

    CHECK_THROWS_AS(fixture.instance.revoke_activation(fixture.make_token(claims)), license_not_revocable_error);
    CHECK(fixture.transport->requests.empty());
}

TEST_CASE("revoke_activation still says a trial or offline license can't be revoked when the claim says so too")
{
    // Their own reason, which apps answer by forgetting the license on the device.
    for (const auto* kind : {"trial", "offline"}) {
        CAPTURE(kind);
        facade_fixture fixture;
        auto claims = moonbase::tests::default_claims();
        claims["revocable"] = false;
        if (std::string(kind) == "trial") {
            claims["trial"] = true;
        } else {
            claims["method"] = "Offline";
        }

        CHECK_THROWS_AS(fixture.instance.revoke_activation(fixture.make_token(claims)),
                        operation_not_supported_error);
        CHECK(fixture.transport->requests.empty());
    }
}

TEST_CASE("revoke_activation posts for a license the customer may revoke")
{
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims();
    claims["revocable"] = true;
    const auto token = fixture.make_token(claims);
    fixture.instance.store().store_local_license(fixture.instance.validator().validate_token(token));
    fixture.transport->responses.push_back(http_response{200, {}, ""});

    fixture.instance.revoke_activation(token);

    CHECK(fixture.transport->requests.size() == 1);
    CHECK_FALSE(fixture.instance.store().load_local_license().has_value());
}

TEST_CASE("revoke_activation keeps the license when Moonbase says only the seller can revoke it")
{
    // The license was validated before the seller turned the setting on.
    facade_fixture fixture;
    const auto token = fixture.make_token(moonbase::tests::default_claims());
    fixture.instance.store().store_local_license(fixture.instance.validator().validate_token(token));
    fixture.transport->responses.push_back(http_response{
        403,
        {},
        R"({"title":"Not allowed","status":403,"detail":"Activations of this product can only be revoked by the seller","errorType":"LicenseNotRevocable"})"});

    CHECK_THROWS_WITH_AS(fixture.instance.revoke_activation(token),
                         "Activations of this product can only be revoked by the seller",
                         license_not_revocable_error);
    CHECK(fixture.transport->requests.size() == 1);
    REQUIRE(fixture.instance.store().load_local_license().has_value());
    CHECK(fixture.instance.store().load_local_license()->token == token);
}

TEST_CASE("revoke_activation keeps the license through a 403 that doesn't say only the seller can revoke it")
{
    facade_fixture fixture;
    const auto token = fixture.make_token(moonbase::tests::default_claims());
    fixture.instance.store().store_local_license(fixture.instance.validator().validate_token(token));
    fixture.transport->responses.push_back(http_response{
        403, {}, R"({"title":"Not allowed","status":403,"detail":"User does not own license"})"});

    try {
        fixture.instance.revoke_activation(token);
        FAIL("expected the revoke to throw");
    } catch (const license_not_revocable_error&) {
        FAIL("a 403 without errorType LicenseNotRevocable must stay an api_error");
    } catch (const api_error& ex) {
        CHECK(ex.status_code() == 403);
    }
    REQUIRE(fixture.instance.store().load_local_license().has_value());
    CHECK(fixture.instance.store().load_local_license()->token == token);
}

TEST_CASE("revoke_activation calls the API and clears the matching local license")
{
    facade_fixture fixture;
    const auto token = fixture.make_token(moonbase::tests::default_claims());
    const auto stored = fixture.instance.validator().validate_token(token);
    fixture.instance.store().store_local_license(stored);

    fixture.transport->responses.push_back(http_response{200, {}, ""});

    fixture.instance.revoke_activation(token);

    REQUIRE(fixture.transport->requests.size() == 1);
    CHECK(fixture.transport->requests.front().url.find(
              "/api/client/licenses/demo-app/revoke") != std::string::npos);
    CHECK_FALSE(fixture.instance.store().load_local_license().has_value());
}

TEST_CASE("revoke_activation leaves an unrelated stored license alone")
{
    facade_fixture fixture;

    auto stored_claims = moonbase::tests::default_claims();
    stored_claims["id"] = "activation-A";
    const auto stored_token = fixture.make_token(stored_claims);
    const auto stored_license =
        fixture.instance.validator().validate_token(stored_token);
    fixture.instance.store().store_local_license(stored_license);

    auto revoke_claims = moonbase::tests::default_claims();
    revoke_claims["id"] = "activation-B";
    const auto revoke_token = fixture.make_token(revoke_claims);

    fixture.transport->responses.push_back(http_response{200, {}, ""});

    fixture.instance.revoke_activation(revoke_token);

    REQUIRE(fixture.transport->requests.size() == 1);
    const auto remaining = fixture.instance.store().load_local_license();
    REQUIRE(remaining.has_value());
    CHECK(remaining->activation_id == "activation-A");
}

TEST_CASE("revoke_activation still POSTs when the local token has expired")
{
    facade_fixture fixture;
    auto claims = moonbase::tests::default_claims();
    claims["exp"] = moonbase::tests::now_seconds() - 60; // already past
    const auto token = fixture.make_token(claims);

    fixture.transport->responses.push_back(http_response{200, {}, ""});

    // Must not throw license_expired_error; the seat is still allocated
    // server-side and the request should reach the API.
    fixture.instance.revoke_activation(token);

    REQUIRE(fixture.transport->requests.size() == 1);
    CHECK(fixture.transport->requests.front().url.find(
              "/api/client/licenses/demo-app/revoke") != std::string::npos);
}

namespace {

class throwing_license_store : public license_store {
public:
    std::optional<license> load_local_license() override
    {
        throw storage_error("load failed");
    }

    void store_local_license(const license&) override {}

    void delete_local_license() override
    {
        throw storage_error("delete failed");
    }
};

} // namespace

TEST_CASE("revoke_activation succeeds even if local store cleanup fails")
{
    auto fingerprints =
        std::make_shared<static_device_id_resolver>("Test Device", "device-id");
    auto transport = std::make_shared<moonbase::tests::recording_transport>();
    auto store = std::make_shared<throwing_license_store>();

    moonbase::tests::generated_key key = moonbase::tests::generate_key();
    licensing_options options;
    options.endpoint = "https://demo.moonbase.sh";
    options.product_id = "demo-app";
    options.public_key = key.public_pem;
    options.account_id = "tenant-1";

    licensing instance(std::move(options), store, fingerprints, transport);

    const auto token = moonbase::tests::make_token(
        key.key.get(), moonbase::tests::default_claims());
    transport->responses.push_back(http_response{200, {}, ""});

    // The server-side seat is freed the moment the API returns 200 — a local
    // storage failure must not turn that into a thrown error that callers
    // would interpret as "retry against a token the server no longer knows".
    instance.revoke_activation(token);

    REQUIRE(transport->requests.size() == 1);
}

namespace {

// Thread-safe counting transport for the concurrent-dedup test. recording_transport's
// vector/deque mutations aren't safe across threads, and we want a hard assertion
// on call count rather than relying on the "no queued response → throw" failure mode.
class counting_transport : public http_transport {
public:
    std::atomic<int> count{0};
    std::string response_body;

    http_response send(const http_request&) override
    {
        count.fetch_add(1, std::memory_order_relaxed);
        return http_response{200, {}, response_body};
    }
};

// Wraps another store to count lock_for_update() calls. Used to verify the
// SDK acquires the cross-process lock around the validate-online critical section.
class tracking_store : public license_store {
public:
    std::atomic<int> lock_count{0};

    std::optional<license> load_local_license() override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return value_;
    }

    void store_local_license(const license& value) override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        value_ = value;
    }

    void delete_local_license() override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        value_.reset();
    }

    std::unique_ptr<store_lock_guard> lock_for_update() override
    {
        lock_count.fetch_add(1, std::memory_order_relaxed);
        return std::make_unique<store_lock_guard>();
    }

private:
    std::mutex mutex_;
    std::optional<license> value_;
};

} // namespace

TEST_CASE("validate_token_online deduplicates concurrent in-process callers")
{
    // Set up a fresh facade with a thread-safe counting transport instead of
    // recording_transport (which is not safe under concurrent send()).
    auto fingerprints =
        std::make_shared<static_device_id_resolver>("Test Device", "device-id");
    auto transport = std::make_shared<counting_transport>();

    moonbase::tests::generated_key key = moonbase::tests::generate_key();
    licensing_options options;
    options.endpoint = "https://demo.moonbase.sh";
    options.product_id = "demo-app";
    options.public_key = key.public_pem;
    options.account_id = "tenant-1";

    licensing instance(std::move(options), nullptr, fingerprints, transport);

    auto stale = moonbase::tests::default_claims();
    stale["validated"] = moonbase::tests::now_seconds() - (10 * 60); // > 5 min min_interval
    const auto stale_token = moonbase::tests::make_token(key.key.get(), stale);

    // The refreshed token the (single) network call will return.
    auto refreshed = moonbase::tests::default_claims();
    refreshed["validated"] = moonbase::tests::now_seconds();
    transport->response_body =
        moonbase::tests::make_token(key.key.get(), refreshed);

    constexpr int thread_count = 16;
    std::atomic<int> ready{0};
    std::atomic<bool> go{false};
    std::atomic<int> success{0};
    std::vector<std::thread> threads;
    threads.reserve(thread_count);

    for (int i = 0; i < thread_count; ++i) {
        threads.emplace_back([&] {
            ready.fetch_add(1);
            while (!go.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            try {
                const auto result = instance.validate_token_online(stale_token);
                if (result.id == "license-123") {
                    success.fetch_add(1, std::memory_order_relaxed);
                }
            } catch (...) {
                // Counted as failure via success not incrementing.
            }
        });
    }

    while (ready.load() < thread_count) {
        std::this_thread::yield();
    }
    go.store(true, std::memory_order_release);

    for (auto& t : threads) t.join();

    CHECK(success.load() == thread_count);
    CHECK(transport->count.load() == 1);
}

TEST_CASE("validate_token_online acquires the store update lock once per online check")
{
    auto fingerprints =
        std::make_shared<static_device_id_resolver>("Test Device", "device-id");
    auto transport = std::make_shared<moonbase::tests::recording_transport>();
    auto store = std::make_shared<tracking_store>();

    moonbase::tests::generated_key key = moonbase::tests::generate_key();
    licensing_options options;
    options.endpoint = "https://demo.moonbase.sh";
    options.product_id = "demo-app";
    options.public_key = key.public_pem;
    options.account_id = "tenant-1";

    licensing instance(std::move(options), store, fingerprints, transport);

    auto fresh_claims = moonbase::tests::default_claims();
    fresh_claims["validated"] = moonbase::tests::now_seconds() - 30; // within throttle window
    const auto fresh_token =
        moonbase::tests::make_token(key.key.get(), fresh_claims);

    // Within the throttle window the SDK must still take the lock — that's
    // exactly the window where two racing processes need to see each other's
    // freshly-persisted validated_at without hitting the network.
    (void)instance.validate_token_online(fresh_token);
    CHECK(store->lock_count.load() == 1);
    CHECK(transport->requests.empty());

    // Offline-activated tokens short-circuit before the lock — no extra
    // contention for processes coordinating on the file.
    auto offline_claims = moonbase::tests::default_claims();
    offline_claims["method"] = "Offline";
    const auto offline_token =
        moonbase::tests::make_token(key.key.get(), offline_claims);
    (void)instance.validate_token_online(offline_token);
    CHECK(store->lock_count.load() == 1);
}

TEST_CASE("validate_token_online persists the refreshed license itself")
{
    facade_fixture fixture;

    auto stale = moonbase::tests::default_claims();
    stale["validated"] = moonbase::tests::now_seconds() - (10 * 60);
    const auto stale_token = fixture.make_token(stale);

    auto refreshed_claims = moonbase::tests::default_claims();
    refreshed_claims["validated"] = moonbase::tests::now_seconds();
    const auto refreshed_token = fixture.make_token(refreshed_claims);
    fixture.transport->responses.push_back(http_response{200, {}, refreshed_token});

    const auto returned = fixture.instance.validate_token_online(stale_token);
    CHECK(returned.token == refreshed_token);

    // The SDK now writes the refresh back so that sibling instances/processes
    // observe the new validated_at on their next call.
    auto stored = fixture.instance.store().load_local_license();
    REQUIRE(stored.has_value());
    CHECK(stored->token == refreshed_token);
}

TEST_CASE("validate_token_online prefers the freshest stored license when reloading under lock")
{
    facade_fixture fixture;

    // The caller passes a stale token (e.g. cached in a sibling plugin instance's
    // memory), but another process has already persisted a fresher one. The SDK
    // re-reads the store under the lock and uses the fresher timestamp for the
    // throttle check, so no network call is needed.
    auto stale_claims = moonbase::tests::default_claims();
    stale_claims["validated"] = moonbase::tests::now_seconds() - (10 * 60);
    const auto stale_token = fixture.make_token(stale_claims);

    auto fresh_claims = moonbase::tests::default_claims();
    fresh_claims["validated"] = moonbase::tests::now_seconds() - 10; // well under min_interval
    const auto fresh_token = fixture.make_token(fresh_claims);
    auto fresh_license = fixture.instance.validator().validate_token(fresh_token);
    fixture.instance.store().store_local_license(fresh_license);

    const auto result = fixture.instance.validate_token_online(stale_token);

    CHECK(fixture.transport->requests.empty());
    CHECK(result.token == fresh_token);
}

TEST_CASE("validate_token_online skips persist when should_persist returns false")
{
    // Models the bridge's "user pressed Deactivate (or activated a different
    // license) while a background revalidation was in flight" race. The
    // refreshed token must still be returned to the caller (it's a valid
    // license — the caller just chooses to discard it), but it must NOT be
    // written to the store, or else the next launch or sibling instance
    // would resurrect the activation the user just cleared.
    facade_fixture fixture;

    auto stale_claims = moonbase::tests::default_claims();
    stale_claims["validated"] = moonbase::tests::now_seconds() - (10 * 60);
    const auto stale_token = fixture.make_token(stale_claims);

    auto refreshed_claims = moonbase::tests::default_claims();
    refreshed_claims["validated"] = moonbase::tests::now_seconds();
    const auto refreshed_token = fixture.make_token(refreshed_claims);
    fixture.transport->responses.push_back(http_response{200, {}, refreshed_token});

    int predicate_calls = 0;
    const auto returned = fixture.instance.validate_token_online(
        stale_token,
        [&] { ++predicate_calls; return false; });

    CHECK(predicate_calls == 1);
    CHECK(returned.token == refreshed_token);
    CHECK_FALSE(fixture.instance.store().load_local_license().has_value());
}

TEST_CASE("validate_token_online persists when should_persist returns true")
{
    facade_fixture fixture;

    auto stale_claims = moonbase::tests::default_claims();
    stale_claims["validated"] = moonbase::tests::now_seconds() - (10 * 60);
    const auto stale_token = fixture.make_token(stale_claims);

    auto refreshed_claims = moonbase::tests::default_claims();
    refreshed_claims["validated"] = moonbase::tests::now_seconds();
    const auto refreshed_token = fixture.make_token(refreshed_claims);
    fixture.transport->responses.push_back(http_response{200, {}, refreshed_token});

    const auto returned = fixture.instance.validate_token_online(
        stale_token, [] { return true; });

    CHECK(returned.token == refreshed_token);
    auto stored = fixture.instance.store().load_local_license();
    REQUIRE(stored.has_value());
    CHECK(stored->token == refreshed_token);
}

TEST_CASE("convert_legacy_license returns the license it converts, without storing it")
{
    facade_fixture fixture;
    const auto converted = fixture.make_token(moonbase::tests::default_claims());
    fixture.transport->responses.push_back(http_response{200, {}, converted});

    const auto returned = fixture.instance.convert_legacy_license("legacy");

    CHECK(returned.token == converted);
    CHECK_FALSE(fixture.instance.store().load_local_license().has_value());
    REQUIRE(fixture.transport->requests.size() == 1);
    CHECK(fixture.transport->requests.front().url.find("/api/client/licenses/demo-app/convert") != std::string::npos);
}

TEST_CASE("validate_token_online does not invoke should_persist on the throttle fast path")
{
    facade_fixture fixture;

    auto fresh_claims = moonbase::tests::default_claims();
    fresh_claims["validated"] = moonbase::tests::now_seconds() - 30; // within min_interval
    const auto fresh_token = fixture.make_token(fresh_claims);

    int predicate_calls = 0;
    (void)fixture.instance.validate_token_online(
        fresh_token,
        [&] { ++predicate_calls; return true; });

    CHECK(predicate_calls == 0);
    CHECK(fixture.transport->requests.empty());
}

TEST_CASE("revoke_activation acquires the store update lock around its cleanup")
{
    // Without the lock, an in-flight validate_token_online in a sibling
    // instance could persist between revoke_activation's load and delete,
    // resurrecting the license the user just revoked. The lock makes the
    // load+delete atomic with respect to any concurrent persist.
    auto fingerprints =
        std::make_shared<static_device_id_resolver>("Test Device", "device-id");
    auto transport = std::make_shared<moonbase::tests::recording_transport>();
    auto store = std::make_shared<tracking_store>();

    moonbase::tests::generated_key key = moonbase::tests::generate_key();
    licensing_options options;
    options.endpoint = "https://demo.moonbase.sh";
    options.product_id = "demo-app";
    options.public_key = key.public_pem;
    options.account_id = "tenant-1";

    licensing instance(std::move(options), store, fingerprints, transport);

    const auto token = moonbase::tests::make_token(
        key.key.get(), moonbase::tests::default_claims());
    transport->responses.push_back(http_response{200, {}, ""});

    const auto baseline = store->lock_count.load();
    instance.revoke_activation(token);

    CHECK(store->lock_count.load() > baseline);
}
