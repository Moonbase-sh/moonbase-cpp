#pragma once

// Activities: what the customer who owns a license does in the app, such as
// turning on a feature or exporting a project, recorded with Moonbase so its
// segments can match on them (POST /api/customer/activities). Authenticated with
// the license token via the "Authorization: LicenseToken <jwt>" scheme, so an
// activity belongs to the customer the license or trial was issued to.
// licensing::record_activity records one for the stored license.

#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "moonbase/client.hpp"
#include "moonbase/detail/time.hpp"
#include "moonbase/detail/url.hpp"
#include "moonbase/errors.hpp"
#include "moonbase/http.hpp"
#include "moonbase/types.hpp"

namespace moonbase {

// Something the customer did in the app, for segments in Moonbase to match on.
// Fields are only ever appended, so a brace-initialized activity keeps its
// meaning.
struct activity {
    // What they did, such as "enabled_feature": 1 to 64 letters, digits, spaces
    // and _ . : -, starting with a letter or digit. Case-sensitive.
    std::string name;
    // At most 25 details, as a JSON object. Keys are 1 to 64 letters, digits and
    // _ . : -, with no spaces. A value is a string (at most 500 characters), a
    // number or a bool; null and empty values are left out. Moonbase refuses an
    // object or an array.
    nlohmann::json properties = nlohmann::json::object();
    // The product the activity was about. Empty (nullopt) is the product the SDK
    // is configured for; an empty string records it without one.
    std::optional<std::string> product_id;
    // When it happened, at most 7 days ago. Empty is when Moonbase receives it.
    std::optional<std::chrono::system_clock::time_point> occurred_at;
    // Your own id for it, at most 200 characters. Moonbase records an id it has
    // seen from this customer once, so sending it again after a failed request
    // is safe. Empty sends none.
    std::string id;
};

// What licensing::record_activity takes besides the name and properties, as
// activity describes them.
struct record_activity_options {
    std::optional<std::string> product_id;
    std::optional<std::chrono::system_clock::time_point> occurred_at;
    std::string id;
};

// An activity Moonbase didn't record, while it recorded the rest.
struct skipped_activity {
    // Its position in the list sent.
    std::size_t index = 0;
    // Why: "ProductNotFound" for a product the account doesn't have,
    // "OccurredAtOutOfRange" for one too long ago, "CustomerNotFound" when the
    // customer is gone. Kept as text, so a reason added later reads as itself.
    std::string reason;
};

struct record_activities_result {
    std::size_t recorded = 0;
    std::vector<skipped_activity> skipped;
};

namespace detail {

inline std::string activities_path(const licensing_options& options)
{
    return trim_trailing_slashes(options.endpoint) + "/api/customer/activities";
}

// One activity as the endpoint takes it. As the other Moonbase SDKs send it:
// the configured product unless the activity names another or none, and null
// and empty property values left out, since Moonbase stores neither.
inline nlohmann::json activity_json(const activity& value, const licensing_options& options)
{
    if (trim_ascii_whitespace(value.name).empty()) {
        throw configuration_error("An activity name is required");
    }
    if (!value.properties.is_null() && !value.properties.is_object()) {
        throw configuration_error("An activity's properties must be a JSON object");
    }

    nlohmann::json body{{"name", value.name}};
    const auto& product_id = value.product_id ? *value.product_id : options.product_id;
    if (!product_id.empty()) {
        body["productId"] = product_id;
    }

    auto properties = nlohmann::json::object();
    if (value.properties.is_object()) {
        for (const auto& entry : value.properties.items()) {
            const auto& property = entry.value();
            if (property.is_null() || (property.is_string() && property.get_ref<const std::string&>().empty())) {
                continue;
            }
            properties[entry.key()] = property;
        }
    }
    if (!properties.empty()) {
        body["properties"] = std::move(properties);
    }

    if (value.occurred_at) {
        body["occurredAt"] = format_iso8601_utc(*value.occurred_at);
    }
    if (!value.id.empty()) {
        body["id"] = value.id;
    }
    return body;
}

} // namespace detail

class activity_client {
public:
    activity_client(licensing_options options, std::shared_ptr<http_transport> transport)
        : options_(std::move(options)), transport_(std::move(transport))
    {
        if (!transport_) {
            throw configuration_error("An HTTP transport is required");
        }
    }

    // POST /api/customer/activities: records 1 to 25 activities for the customer
    // license_token belongs to. One that breaks the rules on activity fails the
    // whole request and records nothing; one naming a product the account doesn't
    // have, for a customer it doesn't have, or that happened more than 7 days ago,
    // is skipped and the rest are recorded.
    //
    // Throws configuration_error without sending anything for an empty list, a
    // blank name or token, or properties that aren't a JSON object. Every failure
    // Moonbase answers is an api_error carrying the status (a 400 whose detail
    // names the activity it refused, a 429 once the account's daily limit is
    // reached), except store_closed_error. None of them says anything against the
    // license, so never delete it for one. A blocking network call: keep it off
    // the audio and UI threads.
    [[nodiscard]] record_activities_result record(const std::vector<activity>& activities,
                                                  std::string_view license_token) const
    {
        if (activities.empty()) {
            throw configuration_error("At least one activity is required");
        }
        const auto token = std::string(license_token);
        if (detail::trim_ascii_whitespace(token).empty()) {
            throw configuration_error("A license token is required to record activities");
        }

        auto list = nlohmann::json::array();
        for (const auto& value : activities) {
            list.push_back(detail::activity_json(value, options_));
        }
        const nlohmann::json body{{"activities", std::move(list)}};

        http_request request;
        request.method = "POST";
        request.url = detail::activities_path(options_);
        request.headers = detail::default_headers(options_, "application/json");
        request.headers["Authorization"] = "LicenseToken " + token;
        request.connect_timeout = options_.http_connect_timeout;
        request.request_timeout = options_.http_request_timeout;
        // Text that isn't UTF-8 is repaired rather than thrown on here: Moonbase
        // then refuses a name it no longer matches, as it would any other.
        request.body = body.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);

        const auto response = transport_->send(request);
        if (response.status_code < 200 || response.status_code >= 300) {
            detail::throw_for_activity_problem(response);
        }

        try {
            const auto json = nlohmann::json::parse(response.body);
            const auto& recorded = json.at("recorded");
            if (!recorded.is_number_integer() || recorded.get<long long>() < 0) {
                throw std::runtime_error("recorded is not a count");
            }
            record_activities_result result;
            result.recorded = recorded.get<std::size_t>();
            if (json.contains("skipped") && !json.at("skipped").is_null()) {
                const auto& skipped = json.at("skipped");
                if (!skipped.is_array()) {
                    throw std::runtime_error("skipped is not a list");
                }
                for (const auto& entry : skipped) {
                    const auto& index = entry.at("index");
                    if (!index.is_number_integer() || index.get<long long>() < 0) {
                        throw std::runtime_error("a skipped index is not a position");
                    }
                    result.skipped.push_back({index.get<std::size_t>(), entry.at("reason").get<std::string>()});
                }
            }
            return result;
        } catch (const std::exception& ex) {
            throw api_error(static_cast<int>(response.status_code),
                            std::string("Could not read the activities response: ") + ex.what());
        }
    }

private:
    licensing_options options_;
    std::shared_ptr<http_transport> transport_;
};

} // namespace moonbase
