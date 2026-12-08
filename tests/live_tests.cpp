#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "moonbase/moonbase.hpp"

#include "test_helpers.hpp"

using namespace moonbase;

namespace {

constexpr const char* demo_public_key = R"(-----BEGIN RSA PUBLIC KEY-----
MIIBCgKCAQEAutOqeUiPMgYjAwQ53CyKhJSqojr2bejce0CshQi9Hd8mNZbkoROx
oS56eIzehFSlX4YwHnF47AR1+fPOe7Q33Cgzd6d9xqksiMH7sWK2mADIlB66vZdW
uk3Me0UMB22Biy1RQbSRMivu79MxCofsympoL/5CFjJLd1u37kxjuRWVLjJS84Rr
3L2W7R7Exnno/giC+L/Dv711mjgstmtlAQm5ZINvFvoLA1eFTDs6nlCs3dpJSiq3
fsBUMT9FtudzS5As54jeT/8MB66fJJ0A1LQ/v5CW8ACQYseFSIoOKErD3xU7QLIJ
ERUn++6CVMPvZo67jVbTY+GCXYfW4gGVZQIDAQAB
-----END RSA PUBLIC KEY-----)";

} // namespace

TEST_CASE("live API activation flow")
{
    const auto enabled = moonbase::tests::getenv_or("MOONBASE_CPP_LIVE_TESTS", "0");
    if (enabled != "1" && enabled != "true" && enabled != "TRUE") {
        return;
    }

    licensing_options options;
    options.endpoint = moonbase::tests::getenv_or("MOONBASE_CPP_ENDPOINT", "https://demo.moonbase.sh");
    options.product_id = moonbase::tests::getenv_or("MOONBASE_CPP_PRODUCT_ID", "demo-app");
    options.public_key = moonbase::tests::getenv_or("MOONBASE_CPP_PUBLIC_KEY", demo_public_key);
    const auto account_id = moonbase::tests::getenv_or("MOONBASE_CPP_ACCOUNT_ID", "");
    if (!account_id.empty()) {
        options.account_id = account_id;
    }
    options.target_platform = platform::unknown;
    options.application_version = "0.1.0-test";
    options.metadata = {{"suite", "moonbase-cpp"}};
    // Force every validate_token_online call to hit the API instead of throttling.
    options.online_validation_min_interval = std::chrono::seconds(0);

    const auto unique_id = "moonbase-cpp-test-" + std::to_string(moonbase::tests::now_seconds());
    auto fingerprints = std::make_shared<static_device_id_resolver>("Moonbase C++ Test", unique_id);
    auto transport = std::make_shared<curl_http_transport>();
    licensing sdk(options, nullptr, fingerprints, transport);

    const auto activation = sdk.request_activation();
    CHECK_FALSE(activation.id.empty());
    CHECK_FALSE(activation.request_url.empty());
    CHECK_FALSE(activation.browser_url.empty());

    CHECK_FALSE(sdk.get_requested_activation(activation).has_value());

    http_request fulfill;
    fulfill.method = "POST";
    fulfill.url = detail::trim_trailing_slashes(options.endpoint) +
        "/api/customer/activations/" +
        activation.id +
        "/trial";
    fulfill.headers = {
        {"Accept", "application/json"},
        {"User-Agent", "moonbase-cpp-live-test"},
        {"x-mb-client", "moonbase-cpp"},
    };
    const auto fulfill_response = transport->send(fulfill);
    INFO(fulfill_response.body);
    REQUIRE(fulfill_response.status_code >= 200);
    REQUIRE(fulfill_response.status_code < 300);

    std::optional<license> fulfilled;
    for (int attempt = 0; attempt < 20 && !fulfilled; ++attempt) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        fulfilled = sdk.get_requested_activation(activation);
    }

    REQUIRE(fulfilled.has_value());
    CHECK(fulfilled->trial);
    CHECK(fulfilled->licensed_product.id == options.product_id);
    CHECK_FALSE(fulfilled->token.empty());

    const auto revalidated = sdk.validate_token_online(fulfilled->token);
    CHECK(revalidated.id == fulfilled->id);
    CHECK(revalidated.activation_id == fulfilled->activation_id);
    CHECK_FALSE(revalidated.token.empty());
    CHECK(revalidated.validated_at >= fulfilled->validated_at);

    // A trial lists the add-ons it can act on (those on sale), and changes nothing.
    // Activating or trying one takes a full license, so that is refused unsent.
    const auto catalog = sdk.list_sub_products(revalidated.token);
    CHECK_FALSE(catalog.currency.empty());
    CHECK_THROWS_AS((void)sdk.activate_sub_product(revalidated.token, "demo-app-pro"), operation_not_supported_error);
}

TEST_CASE("live API trial request")
{
    const auto enabled = moonbase::tests::getenv_or("MOONBASE_CPP_LIVE_TESTS", "0");
    if (enabled != "1" && enabled != "true" && enabled != "TRUE") {
        return;
    }

    licensing_options options;
    options.endpoint = moonbase::tests::getenv_or("MOONBASE_CPP_ENDPOINT", "https://demo.moonbase.sh");
    options.product_id = moonbase::tests::getenv_or("MOONBASE_CPP_PRODUCT_ID", "demo-app");
    options.public_key = moonbase::tests::getenv_or("MOONBASE_CPP_PUBLIC_KEY", demo_public_key);
    const auto account_id = moonbase::tests::getenv_or("MOONBASE_CPP_ACCOUNT_ID", "");
    if (!account_id.empty()) {
        options.account_id = account_id;
    }
    options.target_platform = platform::unknown;
    options.application_version = "0.1.0-test";
    options.metadata = {{"suite", "moonbase-cpp"}};
    options.online_validation_min_interval = std::chrono::seconds(0);

    const auto unique_id = "moonbase-cpp-trial-test-" + std::to_string(moonbase::tests::now_seconds());
    auto fingerprints = std::make_shared<static_device_id_resolver>("Moonbase C++ Test", unique_id);
    licensing sdk(options, nullptr, fingerprints, std::make_shared<curl_http_transport>());

    request_trial_options trial_options;
    trial_options.utm.source = "moonbase-cpp";
    trial_options.utm.medium = "live-test";
    const auto trial = sdk.request_trial(trial_options);
    CHECK(trial.trial);
    CHECK(trial.licensed_product.id == options.product_id);
    CHECK_FALSE(trial.token.empty());

    // A device gets one trial: asking again hands back the same one.
    const auto again = sdk.request_trial();
    CHECK(again.activation_id == trial.activation_id);

    const auto revalidated = sdk.validate_token_online(trial.token);
    CHECK(revalidated.activation_id == trial.activation_id);
    CHECK(revalidated.trial);
}

TEST_CASE("live API trial request, with the account's key set in place of the PEM")
{
    const auto enabled = moonbase::tests::getenv_or("MOONBASE_CPP_LIVE_TESTS", "0");
    if (enabled != "1" && enabled != "true" && enabled != "TRUE") {
        return;
    }

    licensing_options options;
    options.endpoint = moonbase::tests::getenv_or("MOONBASE_CPP_ENDPOINT", "https://demo.moonbase.sh");
    options.product_id = moonbase::tests::getenv_or("MOONBASE_CPP_PRODUCT_ID", "demo-app");
    const auto account_id = moonbase::tests::getenv_or("MOONBASE_CPP_ACCOUNT_ID", "");
    if (!account_id.empty()) {
        options.account_id = account_id;
    }
    options.target_platform = platform::unknown;
    options.application_version = "0.1.0-test";
    options.metadata = {{"suite", "moonbase-cpp"}};
    options.online_validation_min_interval = std::chrono::seconds(0);

    auto transport = std::make_shared<curl_http_transport>();
    http_request jwks;
    jwks.method = "GET";
    jwks.url = detail::trim_trailing_slashes(options.endpoint) + "/api/key/jwks/licenses";
    jwks.headers = {{"Accept", "application/json"}, {"User-Agent", "moonbase-cpp-live-test"}};
    const auto key_set = transport->send(jwks);
    INFO(key_set.body);
    REQUIRE(key_set.status_code == 200);
    options.key_set = key_set.body;

    const auto unique_id = "moonbase-cpp-key-set-test-" + std::to_string(moonbase::tests::now_seconds());
    auto fingerprints = std::make_shared<static_device_id_resolver>("Moonbase C++ Test", unique_id);
    licensing sdk(options, nullptr, fingerprints, transport);

    const auto trial = sdk.request_trial();
    CHECK(trial.trial);
    CHECK(trial.licensed_product.id == options.product_id);

    // The trial verified against the set. A post-quantum token names the key
    // that signed it, and an RS256 one may name none; one it names is the set's.
    const auto header = nlohmann::json::parse(
        detail::bytes_to_string(detail::base64url_decode(trial.token.substr(0, trial.token.find('.')))));
    INFO(header.dump());
    const auto algorithm = header.at("alg").get<std::string>();
    CHECK(detail::is_supported_signature_algorithm(algorithm));
    CHECK((algorithm == "RS256" || header.contains("kid")));
    if (header.contains("kid")) {
        const auto published = nlohmann::json::parse(key_set.body);
        const auto& keys = published.at("keys");
        CHECK(std::any_of(keys.begin(), keys.end(), [&header](const nlohmann::json& key) {
            return key.value("kid", "") == header.at("kid").get<std::string>();
        }));
    }

    const auto revalidated = sdk.validate_token_online(trial.token);
    CHECK(revalidated.activation_id == trial.activation_id);
}
