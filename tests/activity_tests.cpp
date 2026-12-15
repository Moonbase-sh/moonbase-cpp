#include <doctest/doctest.h>

#include <chrono>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include <nlohmann/json.hpp>

#include "moonbase/activities.hpp"
#include "moonbase/device_id_resolver.hpp"
#include "moonbase/licensing.hpp"

#include "test_helpers.hpp"

using namespace moonbase;

namespace {

const char* const nil_guid = "00000000-0000-0000-0000-000000000000";

struct activity_fixture {
    moonbase::tests::generated_key key = moonbase::tests::generate_key();
    std::shared_ptr<static_device_id_resolver> device_ids =
        std::make_shared<static_device_id_resolver>("Test Device", "device-id");
    std::shared_ptr<moonbase::tests::recording_transport> transport =
        std::make_shared<moonbase::tests::recording_transport>();
    licensing instance{options(), nullptr, device_ids, transport};

    licensing_options options() const
    {
        licensing_options value;
        value.endpoint = "https://demo.moonbase.sh/";
        value.product_id = "demo-app";
        value.public_key = key.public_pem;
        value.account_id = "tenant-1";
        value.client_info = "moonbase-juce/9.9 (JUCE v8; TestOS)";
        value.http_connect_timeout = std::chrono::milliseconds{1234};
        value.http_request_timeout = std::chrono::milliseconds{5678};
        return value;
    }

    // Stores a license for the customer the claims name, and returns its token.
    std::string store(nlohmann::json claims = moonbase::tests::default_claims())
    {
        const auto token = moonbase::tests::make_token(key.key.get(), std::move(claims));
        instance.store().store_local_license(instance.validator().validate_token(token));
        return token;
    }

    void respond(long status, std::string body, std::map<std::string, std::string> headers = {})
    {
        transport->responses.push_back(http_response{status, std::move(headers), std::move(body)});
    }

    nlohmann::json sent_activities(std::size_t request = 0) const
    {
        return nlohmann::json::parse(transport->requests.at(request).body).at("activities");
    }
};

const char* const recorded_one = R"({"recorded":1,"skipped":[]})";

} // namespace

TEST_CASE("record_activity records it for the stored license's customer, about the configured product")
{
    activity_fixture fixture;
    const auto token = fixture.store();
    fixture.respond(200, recorded_one);

    const bool recorded = fixture.instance.record_activity(
        "enabled_feature",
        {{"feature", "sidechain"}, {"presets", 3}, {"gain", 0.5}, {"beta", true}, {"note", nullptr}, {"empty", ""}});

    CHECK(recorded);
    REQUIRE(fixture.transport->requests.size() == 1);
    const auto& request = fixture.transport->requests.front();
    CHECK(request.method == "POST");
    CHECK(request.url == "https://demo.moonbase.sh/api/customer/activities");
    CHECK(request.headers.at("Authorization") == "LicenseToken " + token);
    CHECK(request.headers.at("Content-Type") == "application/json");
    CHECK(request.headers.at("x-mb-client") == "moonbase-cpp");
    CHECK(request.headers.at("User-Agent").find("moonbase-cpp/") == 0);
    CHECK(request.headers.at("User-Agent").find("moonbase-juce/9.9 (JUCE v8; TestOS)") != std::string::npos);
    CHECK(request.connect_timeout == std::chrono::milliseconds{1234});
    CHECK(request.request_timeout == std::chrono::milliseconds{5678});
    CHECK(nlohmann::json::parse(request.body) == nlohmann::json{
        {"activities", {{
            {"name", "enabled_feature"},
            {"productId", "demo-app"},
            {"properties", {{"feature", "sidechain"}, {"presets", 3}, {"gain", 0.5}, {"beta", true}}},
        }}},
    });
}

TEST_CASE("record_activity takes another product, or none, a time and an id")
{
    activity_fixture fixture;
    fixture.store();
    fixture.respond(200, recorded_one);
    fixture.respond(200, recorded_one);

    record_activity_options other;
    other.product_id = "expansion";
    other.occurred_at = std::chrono::system_clock::time_point{std::chrono::seconds{1794132000}};
    other.id = "evt-1";
    fixture.instance.record_activity("opened_preset", nlohmann::json::object(), other);

    record_activity_options none;
    none.product_id = "";
    fixture.instance.record_activity("opened_app", nullptr, none);

    CHECK(fixture.sent_activities(0) == nlohmann::json::array({{
        {"name", "opened_preset"},
        {"productId", "expansion"},
        {"occurredAt", "2026-11-08T10:00:00Z"},
        {"id", "evt-1"},
    }}));
    CHECK(fixture.sent_activities(1) == nlohmann::json::array({{{"name", "opened_app"}}}));
}

TEST_CASE("record_activity returns false when Moonbase skipped the activity")
{
    activity_fixture fixture;
    fixture.store();
    fixture.respond(200, R"({"recorded":0,"skipped":[{"index":0,"reason":"ProductNotFound"}]})");

    record_activity_options options;
    options.product_id = "gone";
    CHECK_FALSE(fixture.instance.record_activity("enabled_feature", nlohmann::json::object(), options));
}

namespace {

// Notes whether the store's update lock was held when the license was read, and
// when the request went out.
class lock_noting_store : public memory_license_store {
public:
    int depth = 0;
    std::vector<int> depth_at_load;

    std::optional<license> load_local_license() override
    {
        depth_at_load.push_back(depth);
        return memory_license_store::load_local_license();
    }

    std::unique_ptr<store_lock_guard> lock_for_update() override
    {
        struct held : store_lock_guard {
            held(std::unique_ptr<store_lock_guard> inner, int& depth) : inner_(std::move(inner)), depth_(depth)
            {
                ++depth_;
            }
            ~held() override { --depth_; }
            std::unique_ptr<store_lock_guard> inner_;
            int& depth_;
        };
        return std::make_unique<held>(memory_license_store::lock_for_update(), depth);
    }
};

class depth_noting_transport : public moonbase::tests::recording_transport {
public:
    explicit depth_noting_transport(std::shared_ptr<lock_noting_store> store) : store_(std::move(store)) {}
    std::vector<int> depth_at_send;

    http_response send(const http_request& request) override
    {
        depth_at_send.push_back(store_->depth);
        return recording_transport::send(request);
    }

private:
    std::shared_ptr<lock_noting_store> store_;
};

} // namespace

TEST_CASE("record_activity reads the stored license under the store's lock, and sends without it")
{
    activity_fixture fixture;
    const auto token = moonbase::tests::make_token(fixture.key.key.get(), moonbase::tests::default_claims());
    auto store = std::make_shared<lock_noting_store>();
    store->store_local_license(fixture.instance.validator().validate_token(token));
    auto transport = std::make_shared<depth_noting_transport>(store);
    transport->responses.push_back(http_response{200, {}, recorded_one});
    licensing instance{fixture.options(), store, fixture.device_ids, transport};

    CHECK(instance.record_activity("enabled_feature"));
    CHECK(store->depth_at_load == std::vector<int>{1});
    CHECK(transport->depth_at_send == std::vector<int>{0});
}

TEST_CASE("record_activity needs a stored license with a customer, and asks nothing without one")
{
    SUBCASE("no stored license")
    {
        activity_fixture fixture;
        CHECK_THROWS_AS(fixture.instance.record_activity("enabled_feature"), no_eligible_license_error);
        CHECK(fixture.transport->requests.empty());
    }

    SUBCASE("a trial started without an account")
    {
        activity_fixture fixture;
        auto claims = moonbase::tests::default_claims();
        claims["trial"] = true;
        claims["u:id"] = nil_guid;
        claims["u:name"] = "";
        claims["u:email"] = "";
        fixture.store(claims);

        try {
            fixture.instance.record_activity("enabled_feature");
            FAIL("expected record_activity to throw");
        } catch (const no_eligible_license_error& ex) {
            CHECK(ex.type() == error_type::no_eligible_license);
        }
        CHECK(fixture.transport->requests.empty());
    }

    SUBCASE("a trial a signed-in customer started is theirs to record for")
    {
        activity_fixture fixture;
        auto claims = moonbase::tests::default_claims();
        claims["trial"] = true;
        fixture.store(claims);
        fixture.respond(200, recorded_one);

        CHECK(fixture.instance.record_activity("enabled_feature"));
    }
}

TEST_CASE("a refused activity is an api_error, and leaves the stored license alone")
{
    activity_fixture fixture;
    const auto token = fixture.store();

    SUBCASE("400: the activity breaks a rule")
    {
        fixture.respond(400, R"({"title":"Invalid activity","detail":"'#nope' is not a valid activity name","status":400})");
        try {
            fixture.instance.record_activity("#nope");
            FAIL("expected record_activity to throw");
        } catch (const license_invalid_error&) {
            FAIL("recording an activity never judges the license");
        } catch (const api_error& ex) {
            CHECK(ex.status_code() == 400);
            CHECK(ex.title() == "Invalid activity");
            CHECK(ex.detail() == "'#nope' is not a valid activity name");
            CHECK(std::string(ex.what()) == "'#nope' is not a valid activity name");
        }
    }

    SUBCASE("400 from model validation: too many activities")
    {
        fixture.respond(400, R"({"title":"One or more validation errors occurred.","status":400,"errors":{"Activities":["The field Activities must be a string or array type with a maximum length of '25'."]}})");
        try {
            fixture.instance.record_activity("enabled_feature");
            FAIL("expected record_activity to throw");
        } catch (const api_error& ex) {
            CHECK(ex.status_code() == 400);
            CHECK(std::string(ex.what()).find("maximum length of '25'") != std::string::npos);
        }
    }

    SUBCASE("401: a token Moonbase doesn't accept")
    {
        fixture.respond(401, "");
        try {
            fixture.instance.record_activity("enabled_feature");
            FAIL("expected record_activity to throw");
        } catch (const license_invalid_error&) {
            FAIL("recording an activity never judges the license");
        } catch (const api_error& ex) {
            CHECK(ex.status_code() == 401);
        }
    }

    SUBCASE("429: the account's daily limit")
    {
        fixture.respond(429, R"({"title":"Daily activity limit reached","status":429})", {{"Retry-After", "3600"}});
        try {
            fixture.instance.record_activity("enabled_feature");
            FAIL("expected record_activity to throw");
        } catch (const api_error& ex) {
            CHECK(ex.status_code() == 429);
            CHECK(ex.title() == "Daily activity limit reached");
            CHECK(ex.retry_after() == std::chrono::seconds{3600});
        }
    }

    SUBCASE("unreachable")
    {
        // recording_transport throws when nothing is queued, as a transport does
        // when no answer arrives.
        CHECK_THROWS(fixture.instance.record_activity("enabled_feature"));
    }

    const auto stored = fixture.instance.store().load_local_license();
    REQUIRE(stored);
    CHECK(stored->token == token);
}

TEST_CASE("activities().record sends several at once with the token given")
{
    activity_fixture fixture;
    fixture.respond(200, R"({"recorded":1,"skipped":[{"index":1,"reason":"OccurredAtOutOfRange"},{"index":2,"reason":"ProductNotFound"}]})");

    activity first;
    first.name = "opened_app";
    first.id = "evt-1";
    first.occurred_at = std::chrono::system_clock::time_point{std::chrono::seconds{1794132000}};
    activity second;
    second.name = "exported_mix";
    second.properties = {{"format", "wav"}};
    second.id = "evt-2";
    activity third;
    third.name = "opened_preset";
    third.product_id = "gone";

    const auto result = fixture.instance.activities().record({first, second, third}, "trial-token");

    CHECK(result.recorded == 1);
    REQUIRE(result.skipped.size() == 2);
    CHECK(result.skipped[0].index == 1);
    CHECK(result.skipped[0].reason == "OccurredAtOutOfRange");
    CHECK(result.skipped[1].index == 2);
    CHECK(result.skipped[1].reason == "ProductNotFound");

    REQUIRE(fixture.transport->requests.size() == 1);
    CHECK(fixture.transport->requests.front().headers.at("Authorization") == "LicenseToken trial-token");
    CHECK(fixture.sent_activities() == nlohmann::json{
        {{"name", "opened_app"}, {"productId", "demo-app"}, {"occurredAt", "2026-11-08T10:00:00Z"}, {"id", "evt-1"}},
        {{"name", "exported_mix"}, {"productId", "demo-app"}, {"properties", {{"format", "wav"}}}, {"id", "evt-2"}},
        {{"name", "opened_preset"}, {"productId", "gone"}},
    });
}

TEST_CASE("activities().record reads an answer without skipped as none skipped")
{
    activity_fixture fixture;
    fixture.respond(200, R"({"recorded":1})");

    activity value;
    value.name = "opened_app";
    const auto result = fixture.instance.activities().record({value}, "license-token");

    CHECK(result.recorded == 1);
    CHECK(result.skipped.empty());
}

TEST_CASE("activities().record reports an answer it cannot read as an api_error")
{
    activity value;
    value.name = "opened_app";

    for (const auto* body : {"<html>ok</html>", R"({"recorded":"1"})", R"({"recorded":1,"skipped":"none"})"}) {
        CAPTURE(body);
        activity_fixture fixture;
        fixture.respond(200, body);
        try {
            std::ignore = fixture.instance.activities().record({value}, "license-token");
            FAIL("expected record to throw");
        } catch (const api_error& ex) {
            CHECK(ex.status_code() == 200);
        }
    }
}

TEST_CASE("activities().record refuses what it can tell is wrong without sending it")
{
    activity_fixture fixture;
    activity value;
    value.name = "opened_app";

    CHECK_THROWS_AS(std::ignore = fixture.instance.activities().record({}, "license-token"), configuration_error);
    CHECK_THROWS_AS(std::ignore = fixture.instance.activities().record({value}, "  "), configuration_error);

    activity blank;
    blank.name = " ";
    CHECK_THROWS_AS(std::ignore = fixture.instance.activities().record({blank}, "license-token"), configuration_error);

    activity list_properties;
    list_properties.name = "opened_app";
    list_properties.properties = nlohmann::json::array({"a", "b"});
    CHECK_THROWS_AS(std::ignore = fixture.instance.activities().record({list_properties}, "license-token"),
                    configuration_error);

    CHECK(fixture.transport->requests.empty());
}

TEST_CASE("activities().record sends text that isn't UTF-8 repaired rather than throwing")
{
    activity_fixture fixture;
    fixture.respond(200, recorded_one);

    activity value;
    value.name = "opened_app";
    value.properties = {{"preset", std::string("Bass \xff")}};
    std::ignore = fixture.instance.activities().record({value}, "license-token");

    CHECK(fixture.sent_activities().at(0).at("properties").at("preset") == "Bass \xef\xbf\xbd");
}

TEST_CASE("activity keeps its brace-initialized fields in place")
{
    // Fields are appended, so a positional initializer written against an
    // earlier activity still means what it did.
    const activity value{"exported_mix", {{"format", "wav"}}, std::string("demo-app"), std::nullopt, "evt-1"};
    CHECK(value.name == "exported_mix");
    CHECK(value.properties.at("format") == "wav");
    CHECK(value.product_id == "demo-app");
    CHECK_FALSE(value.occurred_at.has_value());
    CHECK(value.id == "evt-1");
}
