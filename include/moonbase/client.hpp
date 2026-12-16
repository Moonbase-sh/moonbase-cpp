#pragma once

#include <algorithm>
#include <cctype>
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "moonbase/detail/url.hpp"
#include "moonbase/device_id_resolver.hpp"
#include "moonbase/errors.hpp"
#include "moonbase/fingerprint_spec.hpp"
#include "moonbase/http.hpp"
#include "moonbase/types.hpp"
#include "moonbase/validator.hpp"

namespace moonbase {

namespace detail {

inline std::string version_string()
{
#ifdef MOONBASE_CPP_VERSION
    return MOONBASE_CPP_VERSION;
#else
    return "0.0.0";
#endif
}

// Every transport we ship assembles headers into a single line, so a CR or LF in
// a caller-supplied client_info would inject a header and an embedded NUL would
// silently truncate one. Control characters become spaces, runs of whitespace
// collapse, and the result is trimmed and capped, so the User-Agent stays a
// well-formed, bounded token list however many integration layers appended to it.
inline std::string sanitize_client_info(const std::string& value)
{
    // Generous for a stack of "Name/Version (comment)" segments, and well under
    // the per-line header limits proxies enforce: an oversized User-Agent fails
    // as an opaque 400/431 that is undebuggable from the field.
    constexpr std::string::size_type max_length = 256;

    std::string result;
    for (const char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        if (byte < 0x20 || byte == 0x7F || byte == ' ') {
            if (!result.empty() && result.back() != ' ') {
                result.push_back(' '); // leading runs drop, interior runs collapse
            }
        } else {
            result.push_back(character);
        }
        if (result.size() >= max_length) {
            break;
        }
    }
    while (!result.empty() && result.back() == ' ') {
        result.pop_back();
    }
    return result;
}

inline std::string request_path(const licensing_options& options)
{
    return trim_trailing_slashes(options.endpoint) +
        "/api/client/activations/" +
        url_encode(options.product_id) +
        "/request";
}

inline std::string trial_request_path(const licensing_options& options)
{
    return trim_trailing_slashes(options.endpoint) +
        "/api/client/trials/" +
        url_encode(options.product_id) +
        "/request";
}

inline std::string validate_path(const licensing_options& options)
{
    return trim_trailing_slashes(options.endpoint) +
        "/api/client/licenses/" +
        url_encode(options.product_id) +
        "/validate";
}

inline std::string revoke_path(const licensing_options& options)
{
    return trim_trailing_slashes(options.endpoint) +
        "/api/client/licenses/" +
        url_encode(options.product_id) +
        "/revoke";
}

// Not under the product: the merchant's validation endpoint says which product
// the license is for.
inline std::string migrate_path(const licensing_options& options)
{
    return trim_trailing_slashes(options.endpoint) + "/api/client/licenses/migrate";
}

inline std::string convert_path(const licensing_options& options)
{
    return trim_trailing_slashes(options.endpoint) +
        "/api/client/licenses/" +
        url_encode(options.product_id) +
        "/convert";
}

inline std::string sub_products_path(const licensing_options& options)
{
    return trim_trailing_slashes(options.endpoint) +
        "/api/client/licenses/" +
        url_encode(options.product_id) +
        "/sub-products";
}

// action is "activate" or "trial". The id goes in as given: the server takes the
// add-on's own part of its product ID or its whole ID.
inline std::string sub_product_path(const licensing_options& options,
                                    std::string_view sub_product_id,
                                    const char* action)
{
    return sub_products_path(options) + "/" + url_encode(sub_product_id) + "/" + action;
}

inline std::map<std::string, std::string> client_query(const licensing_options& options)
{
    std::map<std::string, std::string> query{{"format", "JWT"}};
    if (options.target_platform != platform::unknown) {
        query["platform"] = to_string(options.target_platform);
    }
    if (options.application_version) {
        query["appVersion"] = *options.application_version;
    }
    for (const auto& [key, value] : options.metadata) {
        if (!value.empty()) {
            query["meta[" + key + "]"] = value;
        }
    }
    // Only sent when off, the server's default
    if (!options.auto_activate_sub_products) {
        query["autoActivateSubProducts"] = "false";
    }
    return query;
}

// The tags as Moonbase reads them off the query: utm_source and the rest.
inline void add_utm_query(std::map<std::string, std::string>& query, const utm_tags& utm)
{
    const std::pair<const char*, const std::string*> tags[] = {
        {"utm_source", &utm.source},
        {"utm_medium", &utm.medium},
        {"utm_campaign", &utm.campaign},
        {"utm_term", &utm.term},
        {"utm_content", &utm.content},
        {"utm_referrer", &utm.referrer},
    };
    for (const auto& [key, value] : tags) {
        if (!value->empty()) {
            query[key] = *value;
        }
    }
}

// The User-Agent: this SDK, then the integrations built on it, outermost last.
// Moonbase reads which SDK an app uses from it, online and in a machine file.
inline std::string user_agent(const licensing_options& options)
{
    std::string user_agent = "moonbase-cpp/" + version_string();
    if (options.client_info) {
        // Sanitise before the emptiness check: a segment that is only whitespace
        // or control characters must not leave a dangling separator behind.
        const auto client_info = sanitize_client_info(*options.client_info);
        if (!client_info.empty()) {
            user_agent += " " + client_info;
        }
    }
    return user_agent;
}

// The kids x-mb-signing-keys lists, in order: those of the keys the app can
// verify with, less any the comma-separated header can't carry (with a comma,
// a space or a control character).
inline std::vector<std::string> sendable_signing_key_ids(const std::vector<std::string>& key_ids)
{
    std::vector<std::string> sendable;
    for (const auto& kid : key_ids) {
        const bool fits = !kid.empty() && std::all_of(kid.begin(), kid.end(), [](char c) {
            return c > ' ' && c < 0x7f && c != ',';
        });
        if (fits) {
            sendable.push_back(kid);
        }
    }
    return sendable;
}

inline std::map<std::string, std::string> default_headers(const licensing_options& options,
                                                          const std::string& content_type = {})
{
    std::map<std::string, std::string> headers{
        {"Accept", "application/json, application/jwt, text/plain"},
        {"User-Agent", user_agent(options)},
        {"x-mb-client", "moonbase-cpp"},
    };
    if (!content_type.empty()) {
        headers["Content-Type"] = content_type;
    }
    return headers;
}

struct problem_details {
    std::string title;
    std::string detail;
    std::string error_type;
};

// An HTML or XML page where JSON or a token belongs: a proxy, CDN or captive
// portal answered instead of the API.
inline bool looks_like_markup(const std::string& body)
{
    const auto trimmed = trim_ascii_whitespace(body);
    return !trimmed.empty() && trimmed.front() == '<';
}

// The model-validation 400 carries no detail, only a field-to-messages map.
// One message (the first field by name) is what a developer needs to see.
inline std::string first_validation_error(const nlohmann::json& problem)
{
    if (!problem.contains("errors") || !problem.at("errors").is_object()) {
        return {};
    }
    for (const auto& entry : problem.at("errors").items()) {
        const auto& messages = entry.value();
        if (messages.is_array() && !messages.empty() && messages.front().is_string()) {
            const auto message = messages.front().get<std::string>();
            return entry.key().empty() ? message : entry.key() + ": " + message;
        }
    }
    return {};
}

inline problem_details parse_problem(const std::string& body)
{
    // Long enough for any message the API writes, short enough that an error
    // page nobody parsed cannot become an exception message.
    constexpr std::size_t max_plain_text_length = 200;

    problem_details result;
    if (body.empty()) {
        return result;
    }
    try {
        const auto problem = nlohmann::json::parse(body);
        if (problem.is_string()) {
            // BadRequest("...") on an endpoint that otherwise answers JSON, e.g.
            // "Trials can not be revoked".
            result.detail = problem.get<std::string>();
            return result;
        }
        if (!problem.is_object()) {
            return result;
        }
        if (problem.contains("title") && problem.at("title").is_string()) {
            result.title = problem.at("title").get<std::string>();
        }
        if (problem.contains("detail") && problem.at("detail").is_string()) {
            result.detail = problem.at("detail").get<std::string>();
        }
        if (result.detail.empty()) {
            result.detail = first_validation_error(problem);
        }
        if (result.detail.empty() && result.title.empty() && problem.contains("message") &&
            problem.at("message").is_string()) {
            // The API gateway's own 502 and 504 bodies, e.g. {"message":"Endpoint
            // request timed out"}. Worth quoting, but not the API's verdict.
            result.detail = problem.at("message").get<std::string>();
        }
        if (problem.contains("errorType") && problem.at("errorType").is_string()) {
            result.error_type = problem.at("errorType").get<std::string>();
        }
    } catch (const std::exception&) {
        // Not JSON. A short line of plain text is still worth quoting, since the
        // same bare-string answers come back as text/plain to some clients.
        const auto text = trim_ascii_whitespace(body);
        if (!text.empty() && text.size() <= max_plain_text_length && !looks_like_markup(text) &&
            text.find_first_of("\r\n") == std::string::npos) {
            result.detail = text;
        }
    }
    return result;
}

inline std::string problem_message(long status_code, const problem_details& problem)
{
    if (!problem.detail.empty()) {
        return problem.detail;
    }
    if (!problem.title.empty()) {
        return problem.title;
    }
    return "Moonbase API request failed with HTTP " + std::to_string(status_code);
}

// A Retry-After given in seconds, the form the rate limiter in front of the API
// sends with its 429. An HTTP-date is ignored rather than parsed: nothing in front
// of the API sends one.
inline std::optional<std::chrono::seconds> retry_after(const http_response& response)
{
    constexpr std::string_view name = "retry-after";
    for (const auto& [key, value] : response.headers) {
        if (key.size() != name.size() ||
            !std::equal(key.begin(), key.end(), name.begin(), [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == b;
            })) {
            continue;
        }
        const auto text = trim_ascii_whitespace(value);
        // Nine digits is over thirty years, so the conversion cannot overflow.
        if (text.empty() || text.size() > 9 ||
            !std::all_of(text.begin(), text.end(), [](char c) {
                return std::isdigit(static_cast<unsigned char>(c)) != 0;
            })) {
            return std::nullopt;
        }
        return std::chrono::seconds{std::stol(text)};
    }
    return std::nullopt;
}

// A closed store answers every request with 410 StoreClosed, whatever was asked,
// so every endpoint reads this before anything else. The errorType is Moonbase's
// own extension, which is what makes it safe to treat as final: a 410 from
// anything else carries none and stays an api_error.
inline void throw_if_store_closed(const problem_details& problem)
{
    if (problem.error_type == "StoreClosed") {
        throw store_closed_error(problem.detail.empty() ? "This store has closed." : problem.detail);
    }
}

// The problem as a JSON object, or empty when the body is not one.
inline std::optional<nlohmann::json> problem_object(const std::string& body)
{
    try {
        auto problem = nlohmann::json::parse(body);
        if (problem.is_object()) {
            return problem;
        }
    } catch (const std::exception&) {
    }
    return std::nullopt;
}

// A string field of a problem, or empty when it is missing, blank or not a
// string: the extensions a problem carries are read leniently, so a change to
// one never hides the error itself.
inline std::optional<std::string> problem_string(const nlohmann::json& problem, const char* key)
{
    if (!problem.contains(key) || !problem.at(key).is_string()) {
        return std::nullopt;
    }
    auto value = problem.at(key).get<std::string>();
    if (trim_ascii_whitespace(value).empty()) {
        return std::nullopt;
    }
    return value;
}

// What a license covers, as the API describes it in a ReleaseNotCovered problem
// or a product's releaseAccess, or empty when it says nothing about the dates or
// majors covered.
inline std::optional<license_release_access> release_access_from(const nlohmann::json& owner)
{
    if (!owner.contains("releaseAccess") || !owner.at("releaseAccess").is_object()) {
        return std::nullopt;
    }
    const auto& value = owner.at("releaseAccess");

    license_release_access access;
    if (auto until = problem_string(value, "updatesUntil")) {
        try {
            access.updates_until = parse_api_timestamp(*until);
        } catch (const std::exception&) {
            // Left out, like any field of the problem that can't be read.
        }
    }
    if (value.contains("upToMajor") && value.at("upToMajor").is_number_integer()) {
        if (const auto major = value.at("upToMajor").get<long long>(); major >= 0) {
            access.up_to_major = major;
        }
    }
    if (!access.updates_until && !access.up_to_major) {
        return std::nullopt;
    }
    access.up_to_version = problem_string(value, "upToVersion");
    return access;
}

// application_version as Moonbase reads it (MAJOR.MINOR.PATCH), or as given when
// it can't be read that way.
inline std::string app_version_text(const licensing_options& options)
{
    if (!options.application_version) {
        return {};
    }
    if (const auto version = parse_app_version(*options.application_version)) {
        return std::to_string(version->major) + "." + std::to_string(version->minor) + "."
            + std::to_string(version->patch);
    }
    return *options.application_version;
}

// A 400 whose errorType says the license or this device's activation was revoked.
inline void throw_if_revoked(const problem_details& problem, const std::string& message)
{
    if (problem.error_type == "LicenseRevoked") {
        throw license_revoked_error(message, false);
    }
    if (problem.error_type == "LicenseActivationRevoked") {
        throw license_revoked_error(message, true);
    }
}

// Moonbase's refusal to revoke an activation that only the seller can revoke.
// Read by its errorType alone, whatever the status: a 403 without it (another
// customer's license, a proxy) stays what throw_for_problem makes of it.
inline void throw_if_not_revocable(const http_response& response)
{
    const auto problem = parse_problem(response.body);
    if (problem.error_type == "LicenseNotRevocable") {
        throw license_not_revocable_error(problem_message(response.status_code, problem));
    }
}

[[noreturn]] inline void throw_api_error(const http_response& response, const problem_details& problem)
{
    throw api_error(
        static_cast<int>(response.status_code),
        problem_message(response.status_code, problem),
        problem.title,
        problem.detail,
        retry_after(response));
}

// The shared mapping for the license endpoints. A 400 is a definitive refusal of
// what was sent, so it becomes license_invalid_error (license_expired_error for an
// expired license, license_revoked_error for a revoked one); everything else,
// including rate limiting and 5xx failures, stays an api_error that is worth
// retrying.
//
// That includes a 403 or 404, although /validate and /revoke send those for a
// license that no longer exists or changed hands. Their body is stock ASP.NET
// ProblemDetails with no errorType, which a misrouted request gets from any other
// ASP.NET service too, and reading it as final would skip the offline grace
// period and lock a valid license over a routing fault. A refusal that carries
// one of Moonbase's own errorTypes is read by it instead, as revoke_activation
// reads LicenseNotRevocable.
[[noreturn]] inline void throw_for_problem(const http_response& response)
{
    const auto problem = parse_problem(response.body);
    throw_if_store_closed(problem);

    if (problem.error_type == "LicenseExpired") {
        throw license_expired_error(problem_message(response.status_code, problem));
    }

    if (response.status_code == 400) {
        throw_if_revoked(problem, problem_message(response.status_code, problem));
        // Older servers said "expired" without an errorType. Only trusted on a
        // 400, so a gateway's 5xx page that mentions an expired session can never
        // pass for a definitive license verdict.
        if (problem.title.find("expired") != std::string::npos ||
            problem.detail.find("expired") != std::string::npos) {
            throw license_expired_error(problem_message(response.status_code, problem));
        }
        throw license_invalid_error(problem_message(response.status_code, problem));
    }

    throw_api_error(response, problem);
}

// The inventory endpoints never judge the license: a token they cannot use just
// makes the request anonymous. Their 400s are about the product id, version or
// platform asked for, so every failure other than a closed store, and a release
// the customer's licenses don't cover, is an api_error carrying the status.
[[noreturn]] inline void throw_for_inventory_problem(const http_response& response)
{
    const auto problem = parse_problem(response.body);
    throw_if_store_closed(problem);
    if (problem.error_type == "ReleaseNotCovered") {
        const auto body = problem_object(response.body);
        throw release_not_covered_error(
            problem.detail.empty() ? "Your license doesn't cover this version" : problem.detail,
            std::nullopt,
            {},
            body ? release_access_from(*body) : std::nullopt,
            body ? problem_string(*body, "upgradeUrl") : std::nullopt);
    }
    throw_api_error(response, problem);
}

// Recording an activity never judges the license the token belongs to, so every
// failure but a closed store is an api_error carrying the status: a 400 whose
// detail names the activity Moonbase refused (sending it again won't help), a 429
// once the account's daily limit is reached, a 401 for a token it can't use.
// None of them is a reason to delete the stored license.
[[noreturn]] inline void throw_for_activity_problem(const http_response& response)
{
    const auto problem = parse_problem(response.body);
    throw_if_store_closed(problem);
    throw_api_error(response, problem);
}

// The add-on endpoints answer about two things: the license the request carried,
// and the add-on it asked for. Only an errorType about the license makes a 400 a
// verdict on it (license_invalid_error, or license_expired_error), since an app
// may lock on that. Every other refusal is about the add-on, and leaves the
// license as good as it was: NoEligibleLicense when the customer has no seat of
// it to give, and operation_not_supported_error for an add-on that can't be
// activated or tried from this license, such as one not included in it, or a
// trial asked for from an offline license.
[[noreturn]] inline void throw_for_sub_product_problem(const http_response& response)
{
    const auto problem = parse_problem(response.body);
    throw_if_store_closed(problem);

    const auto message = problem_message(response.status_code, problem);
    if (problem.error_type == "LicenseExpired") {
        throw license_expired_error(message);
    }
    if (response.status_code == 400) {
        throw_if_revoked(problem, message);
        if (problem.error_type == "LicenseInvalid") {
            throw license_invalid_error(message);
        }
        if (problem.error_type == "NoEligibleLicense") {
            throw no_eligible_license_error(message);
        }
        throw operation_not_supported_error(message);
    }

    throw_api_error(response, problem);
}

// The trial endpoint answers about a trial, and no license exists yet to judge.
// Moonbase refuses one it won't start on the device directly with a problem: a
// 400 when the product offers no trials, a 401 when its trials need a signed-in
// customer, and a 403 when they need a newsletter opt-in. Asking again changes
// none of that, so each is operation_not_supported_error.
//
// Only Moonbase's own problem counts: ASP.NET's ProblemDetails, which carries the
// status it was sent with. The gateway and firewall in front of the API answer a
// blocked, throttled or misrouted request with {"message": ...} instead, and a
// proxy with a page of its own. Those, and a 404 (no such product, or a request
// routed elsewhere), stay an api_error: they say nothing about the product.
[[noreturn]] inline void throw_for_trial_problem(const http_response& response)
{
    const auto problem = parse_problem(response.body);
    throw_if_store_closed(problem);

    const auto status = response.status_code;
    if (status == 400 || status == 401 || status == 403) {
        const auto body = problem_object(response.body);
        const bool from_moonbase = body && body->contains("status") && body->at("status").is_number_integer()
            && body->at("status").get<long long>() == status
            && (problem_string(*body, "title") || problem_string(*body, "detail"));
        if (from_moonbase) {
            throw operation_not_supported_error(problem_message(status, problem));
        }
    }

    throw_api_error(response, problem);
}

// A 400 from the activation poll means the request will never complete: it
// expired, was cancelled, or was refused. Kept away from throw_for_problem's
// text match, which would report "Activation request has expired" as an expired
// license; only an explicit LicenseExpired code still means that.
[[noreturn]] inline void throw_for_activation_poll_problem(const http_response& response)
{
    if (response.status_code != 400) {
        throw_for_problem(response);
    }

    const auto problem = parse_problem(response.body);
    throw_if_store_closed(problem);
    const auto& reason = !problem.detail.empty() ? problem.detail : problem.title;
    if (problem.error_type == "LicenseExpired") {
        throw license_expired_error(reason.empty() ? "The license has expired" : reason);
    }
    throw activation_request_error(
        reason.empty() ? "Activation request can no longer be completed (HTTP 400)"
                       : "Activation request can no longer be completed: " + reason);
}

// A 2xx whose body is not a JWT at all did not come from the Moonbase API: a
// captive portal or a proxy answered in its place, usually with a web page. That
// says nothing about the license, so it must not reach the validator, whose
// license_invalid_error would skip the offline grace period and lock out a user
// who merely joined a network that intercepts traffic.
inline void ensure_token_response(const http_response& response)
{
    try {
        const auto parts = split_jwt(trim_ascii_whitespace(response.body));
        if (decode_jwt_json(parts[0], "header").is_object()) {
            return;
        }
    } catch (const std::exception&) {
    }
    throw api_error(
        static_cast<int>(response.status_code),
        "Moonbase API answered HTTP " + std::to_string(response.status_code) +
            " without a license token; a proxy or captive portal may have intercepted the request");
}

// Hard floor between activation polls, protecting the API from callers that poll
// from a fast UI timer or a tight loop. Deliberately not configurable.
inline constexpr std::chrono::milliseconds activation_poll_min_interval{1000};

// The longest Retry-After the poll honours, so a bad header cannot stall an
// activation for good.
inline constexpr std::chrono::seconds activation_poll_max_backoff{300};

// Spaces polls of the same activation request at least
// activation_poll_min_interval apart. Each request has its own slot, so a caller
// polling several requests in turn never starves the later ones. The timestamp
// is taken before the request goes out, so a poll still in flight on another
// thread counts too.
//
// Also honours a Retry-After an earlier poll was told.
class activation_poll_gate {
public:
    using clock = std::chrono::steady_clock;

    bool try_claim(const std::string& request_url, clock::time_point now = clock::now())
    {
        std::lock_guard<std::mutex> guard(mutex_);
        if (now < hold_until_) {
            return false;
        }
        // Polls older than the interval no longer hold anything back. Dropping
        // them keeps the map to the requests polled within the last interval.
        for (auto it = last_poll_.begin(); it != last_poll_.end();) {
            if (now - it->second >= activation_poll_min_interval) {
                it = last_poll_.erase(it);
            } else {
                ++it;
            }
        }
        return last_poll_.emplace(request_url, now).second;
    }

    // Holds back every poll until the server's Retry-After has passed. One hold
    // covers all requests, because the rate limit in front of the API counts
    // requests per client address, not per activation request.
    void back_off(std::chrono::seconds retry_after, clock::time_point now = clock::now())
    {
        std::lock_guard<std::mutex> guard(mutex_);
        // Parenthesised so <windows.h>'s min/max macros cannot expand them.
        hold_until_ = (std::max)(hold_until_, now + (std::min)(retry_after, activation_poll_max_backoff));
    }

private:
    std::mutex mutex_;
    std::map<std::string, clock::time_point> last_poll_;
    clock::time_point hold_until_{};
};

// `text` with each byte that is not part of valid UTF-8 replaced by U+FFFD.
// nlohmann::json's own validator decides, so the result is exactly what a strict
// dump() accepts rather than a second opinion on it.
[[nodiscard]] inline std::string replace_invalid_utf8(const std::string& text)
{
    return nlohmann::json::parse(
               nlohmann::json(text).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace))
        .get<std::string>();
}

// A device id is never repaired the way a device name is. The server would bind
// the repaired id, which the resolver never returns, so the license would take a
// seat and then fail to validate on this very device. Refuse it unsent instead.
inline void require_utf8_device_id(const std::string& device_id)
{
    if (replace_invalid_utf8(device_id) != device_id) {
        throw configuration_error("The device id resolver returned a device id that is not valid UTF-8");
    }
}

} // namespace detail

// request_trial found that this device's trial has ended. A device gets one trial
// of a product, and Moonbase answers a second request with the trial it had.
// trial() is that trial, verified like any license, for a screen that says it
// has ended and when. It unlocks nothing.
//
// A license_expired_error, whose type() is error_type::license_expired, so code
// that catches that already treats it as the end of the trial.
class trial_expired_error : public license_expired_error {
public:
    trial_expired_error(const std::string& message, license trial)
        : license_expired_error(message), trial_(std::move(trial))
    {
    }

    [[nodiscard]] const license& trial() const noexcept { return trial_; }

private:
    license trial_;
};

class license_client {
public:
    license_client(
        licensing_options options,
        std::shared_ptr<device_id_resolver> device_ids,
        std::shared_ptr<license_validator> validator,
        std::shared_ptr<http_transport> transport)
        : options_(std::move(options)),
          device_ids_(std::move(device_ids)),
          validator_(std::move(validator)),
          transport_(std::move(transport))
    {
        if (!device_ids_) {
            throw configuration_error("A fingerprint provider is required");
        }
        if (!validator_) {
            throw configuration_error("A license validator is required");
        }
        if (!transport_) {
            throw configuration_error("An HTTP transport is required");
        }

        // Read once: the validator's keys don't change after it is made.
        for (const auto& kid : detail::sendable_signing_key_ids(validator_->signing_key_ids())) {
            signing_keys_header_ += (signing_keys_header_.empty() ? "" : ",") + kid;
        }
    }

    [[nodiscard]] activation_request request_activation(
        activation_method method = activation_method::online) const
    {
        // Only the request endpoint accepts "method"; client_query is shared
        // with /validate and /revoke, which do not, so add it here.
        auto query = detail::client_query(options_);
        query["method"] = to_string(method);
        const auto url = detail::append_query(detail::request_path(options_), query);

        http_request request;
        request.method = "POST";
        request.url = url;
        request.headers = headers("application/json");
        request.connect_timeout = options_.http_connect_timeout;
        request.request_timeout = options_.http_request_timeout;
        request.body = device_payload().dump();

        const auto response = transport_->send(request);
        if (response.status_code < 200 || response.status_code >= 300) {
            throw_for_license_problem(response);
        }

        try {
            auto result = nlohmann::json::parse(response.body).get<activation_request>();
            // The response carries only id/request/browser, so record what we
            // asked for rather than leaving the default.
            result.method = method;
            return result;
        } catch (const std::exception& ex) {
            throw api_error(
                static_cast<int>(response.status_code),
                std::string("Could not parse activation response: ") + ex.what());
        }
    }

    // POST /api/client/trials/{product}/request: starts the product's trial on
    // this device, with no browser and no customer signed in, and returns it. A
    // device gets one trial: asking again returns the one it had, and once that
    // has ended, throws trial_expired_error carrying it. Doesn't store it;
    // licensing::request_trial says more.
    //
    // Throws operation_not_supported_error when Moonbase won't start the trial
    // here: the product offers none, or only to a signed-in customer.
    [[nodiscard]] license request_trial(const request_trial_options& options = {}) const
    {
        auto query = detail::client_query(options_);
        detail::add_utm_query(query, options.utm);

        http_request request;
        request.method = "POST";
        request.url = detail::append_query(detail::trial_request_path(options_), query);
        request.headers = headers("application/json");
        request.connect_timeout = options_.http_connect_timeout;
        request.request_timeout = options_.http_request_timeout;
        request.body = device_payload().dump();

        const auto response = transport_->send(request);
        if (response.status_code < 200 || response.status_code >= 300) {
            detail::throw_for_trial_problem(response);
        }
        detail::ensure_token_response(response);

        // Moonbase starts the trial for the version the request named, so the
        // device doesn't judge it again, as with an activation. Read even when it
        // has ended, which is how the device learns that it had its trial.
        auto trial = validator_->validate_token_allow_expired(response.body);
        if (trial.expires_at && *trial.expires_at < std::chrono::system_clock::now()) {
            throw trial_expired_error("The trial on this device has ended", std::move(trial));
        }
        return trial;
    }

    // POST /api/client/licenses/migrate: exchanges a license from the system the
    // product was licensed with before Moonbase for a Moonbase license on this
    // device. Moonbase passes what this sends to the validation endpoint the
    // merchant set up for license migration, which decides whether the license is
    // good, whose it is and what it unlocks, and names the device to activate.
    // This sends it as JSON:
    //
    //   {"license": "...", "productId": "...", "deviceSignature": "...", "deviceName": "..."}
    //
    // with productId the product this client is for, which the endpoint checks
    // against the product the license is for rather than trust, and
    // deviceSignature this device's id. Moonbase binds the license to the device
    // the endpoint names, so the endpoint answers with the deviceSignature it was
    // sent, or the license fails to validate here (license_device_mismatch_error)
    // with a seat taken.
    // Doesn't store it; licensing::migrate_license says more.
    //
    // Throws configuration_error, unsent, for a blank license or one that is not
    // UTF-8 text (encode a binary license, as base64 say, and decode it at the
    // endpoint). Otherwise as an activation does: license_invalid_error when the
    // license is refused, by the endpoint (any answer but a 2xx) or by Moonbase,
    // no_eligible_license_error when the customer has no license of the product
    // with a seat free for this device, release_not_covered_error when none of
    // their licenses covers application_version, and license_expired_error for a
    // license that has ended. A 404, which Moonbase answers when it has no such
    // customer or product, and every other failure stay an api_error.
    [[nodiscard]] license migrate_license(std::string_view legacy_license) const
    {
        const auto text = std::string(legacy_license);
        if (detail::trim_ascii_whitespace(text).empty()) {
            throw configuration_error("A license to migrate is required");
        }
        if (detail::replace_invalid_utf8(text) != text) {
            throw configuration_error(
                "The license to migrate is not UTF-8 text; encode a binary license, as base64 say, first");
        }

        auto payload = device_payload();
        payload["license"] = text;
        payload["productId"] = options_.product_id;

        http_request request;
        request.method = "POST";
        request.url = detail::append_query(detail::migrate_path(options_), detail::client_query(options_));
        request.headers = headers("application/json");
        request.connect_timeout = options_.http_connect_timeout;
        request.request_timeout = options_.http_request_timeout;
        request.body = payload.dump();

        const auto response = transport_->send(request);
        if (response.status_code < 200 || response.status_code >= 300) {
            const auto problem = detail::parse_problem(response.body);
            detail::throw_if_store_closed(problem);
            if (problem.error_type == "NoEligibleLicense") {
                throw no_eligible_license_error(detail::problem_message(response.status_code, problem));
            }
            throw_for_license_problem(response);
        }
        detail::ensure_token_response(response);

        // Moonbase activates only a license that covers the version the request
        // named, as for an activation, so the device doesn't judge it again.
        try {
            return validator_->validate_token_ignoring_release_access(response.body);
        } catch (const license_device_mismatch_error& ex) {
            auto message = std::string(ex.what());
            if (!message.empty() && message.back() == '.') {
                message.pop_back();
            }
            throw license_device_mismatch_error(
                message + ". The license migration endpoint named a device other than the deviceSignature it was sent");
        }
    }

    [[nodiscard]] license validate_token_online(std::string_view token) const
    {
        const auto url = detail::append_query(
            detail::validate_path(options_),
            detail::client_query(options_));

        http_request request;
        request.method = "POST";
        request.url = url;
        request.headers = headers("text/plain");
        request.connect_timeout = options_.http_connect_timeout;
        request.request_timeout = options_.http_request_timeout;
        request.body = std::string(token);

        const auto response = transport_->send(request);
        if (response.status_code < 200 || response.status_code >= 300) {
            throw_for_license_problem(response);
        }
        detail::ensure_token_response(response);
        return validator_->validate_token(response.body);
    }

    // Turns a license in Moonbase's earlier format, the three-line file the
    // moonbase_JUCEClient module keeps, into a license token, validated as
    // validate_token_online validates one. When this device's id is a Moonbase
    // device id (mbd2_ and the like) of a newer fingerprint version than the id
    // the license is bound to, Moonbase moves the device's online activation, or
    // its trial, to it, so the device keeps its seat and its trial days.
    // Otherwise, as for an offline activation, the token stays bound to the id
    // the license had, and the resolver has to accept that id for it to validate
    // here.
    //
    // Moonbase can't tell that both ids belong to this computer. Convert only a
    // license bound to an id this device's resolver returns or accepts.
    [[nodiscard]] license convert_legacy_license(std::string_view legacy_license) const
    {
        const auto url = detail::append_query(
            detail::convert_path(options_),
            detail::client_query(options_));

        auto payload = device_payload();
        payload["token"] = std::string(legacy_license);
        // Moonbase moves a device only to one of its own device ids, and refuses
        // any other id that differs from the bound one. Leaving such an id out
        // converts the license where it is instead, which is also all that
        // sending the id the license is already bound to does.
        if (!fingerprint_spec::parse_device_id_stamp(payload.at("deviceSignature").get<std::string>())) {
            payload.erase("deviceSignature");
        }

        http_request request;
        request.method = "POST";
        request.url = url;
        request.headers = headers("application/json");
        request.connect_timeout = options_.http_connect_timeout;
        request.request_timeout = options_.http_request_timeout;
        request.body = payload.dump();

        const auto response = transport_->send(request);
        if (response.status_code < 200 || response.status_code >= 300) {
            throw_for_license_problem(response);
        }
        detail::ensure_token_response(response);

        // Moonbase converted the license. A token that then doesn't validate
        // here says nothing against the license: the app is set up with another
        // account's key, say, or its resolver doesn't accept the id the license
        // is bound to. So not a license_invalid_error, which would read as
        // Moonbase refusing it. A version the license doesn't cover is a verdict
        // on the license, and stays one.
        try {
            return validator_->validate_token(response.body);
        } catch (const release_not_covered_error&) {
            throw;
        } catch (const license_invalid_error& ex) {
            throw configuration_error(
                std::string("Moonbase converted the license, but the license it sent doesn't validate here: ")
                + ex.what());
        }
    }

    void revoke_activation(std::string_view token) const
    {
        const auto url = detail::append_query(
            detail::revoke_path(options_),
            detail::client_query(options_));

        http_request request;
        request.method = "POST";
        request.url = url;
        request.headers = headers("text/plain");
        request.connect_timeout = options_.http_connect_timeout;
        request.request_timeout = options_.http_request_timeout;
        request.body = std::string(token);

        const auto response = transport_->send(request);
        if (response.status_code < 200 || response.status_code >= 300) {
            detail::throw_if_not_revocable(response);
            throw_for_license_problem(response);
        }
        // Success is an empty 200. A web page in its place means something in
        // between answered, and the seat may well still be taken.
        if (detail::looks_like_markup(response.body)) {
            throw api_error(
                static_cast<int>(response.status_code),
                "Moonbase API answered HTTP " + std::to_string(response.status_code) +
                    " with a web page; a proxy or captive portal may have intercepted the request");
        }
    }

    // Returns nullopt while the activation is pending, and also, without contacting
    // the API, when called within detail::activation_poll_min_interval of this
    // client's previous poll of the same request, or before a Retry-After the
    // server sent has passed.
    //
    // A 404 also reads as pending. The API reads requests with eventual
    // consistency, so a fresh one can briefly answer 404, and Moonbase's 404 cannot
    // be told apart from one a proxy sent. A request nobody completes still ends:
    // the server expires it after an hour and answers 400.
    //
    // Throws activation_request_error when the server answers 400: the request
    // expired, was cancelled, or was refused, so stop polling and start a new one.
    // Transport failures, rate limiting and other server errors throw api_error
    // and are worth retrying.
    [[nodiscard]] std::optional<license> get_requested_activation(
        const activation_request& activation) const
    {
        if (!poll_gate_->try_claim(activation.request_url)) {
            return std::nullopt;
        }

        http_request request;
        request.method = "GET";
        request.url = activation.request_url;
        request.headers = headers();
        request.connect_timeout = options_.http_connect_timeout;
        request.request_timeout = options_.http_request_timeout;

        const auto response = transport_->send(request);
        if (response.status_code == 204 || response.status_code == 404) {
            return std::nullopt;
        }
        if (response.status_code < 200 || response.status_code >= 300) {
            if (const auto wait = detail::retry_after(response);
                wait && (response.status_code == 429 || response.status_code == 503)) {
                poll_gate_->back_off(*wait);
            }
            detail::throw_for_activation_poll_problem(response);
        }
        detail::ensure_token_response(response);
        // Moonbase activates only a license that covers the version the request
        // named, and a seat is taken by now, so the device doesn't judge it again.
        return validator_->validate_token_ignoring_release_access(response.body);
    }

    // POST /api/client/licenses/{product}/sub-products/{id}/activate: takes a
    // seat of one of the product's add-ons for the device the license token is
    // bound to, and returns that license again, reporting the add-on in
    // sub_products. Neither stores it nor checks the token locally first;
    // licensing::activate_sub_product does both.
    //
    // Throws no_eligible_license_error when the customer has no seat of the add-on
    // to give, operation_not_supported_error when it can't be activated from this
    // license, and license_invalid_error or license_expired_error when the
    // license itself is no longer good.
    [[nodiscard]] license activate_sub_product(std::string_view token, std::string_view sub_product_id) const
    {
        return post_for_sub_product(token, sub_product_id, "activate");
    }

    // POST /api/client/licenses/{product}/sub-products/{id}/trial: starts the
    // add-on's trial on the device the license token is bound to (or takes a seat
    // of it, when the customer owns it), and returns that license again. Throws as
    // activate_sub_product does.
    [[nodiscard]] license request_sub_product_trial(std::string_view token, std::string_view sub_product_id) const
    {
        return post_for_sub_product(token, sub_product_id, "trial");
    }

    // POST /api/client/licenses/{product}/sub-products: the product's add-ons the
    // customer can do something with, for the device the license or trial token
    // is bound to. Changes nothing. Throws as activate_sub_product does, and
    // api_error for an answer that isn't the add-on list.
    [[nodiscard]] sub_product_catalog list_sub_products(std::string_view token) const
    {
        http_request request;
        request.method = "POST";
        request.url = detail::sub_products_path(options_);
        request.headers = headers("text/plain");
        request.connect_timeout = options_.http_connect_timeout;
        request.request_timeout = options_.http_request_timeout;
        request.body = std::string(token);

        const auto response = transport_->send(request);
        if (response.status_code < 200 || response.status_code >= 300) {
            detail::throw_for_sub_product_problem(response);
        }

        try {
            return nlohmann::json::parse(response.body).get<sub_product_catalog>();
        } catch (const std::exception& ex) {
            throw api_error(
                static_cast<int>(response.status_code),
                std::string("Could not parse the add-on list: ") + ex.what());
        }
    }

private:
    // The device an activation request, a trial or a migration is for, as those
    // endpoints take it. The API refuses a blank device name or id outright. The
    // name is only a label, so stand in for one the host could not supply (a
    // failed host name lookup, a custom resolver), and let a byte in it that is
    // not UTF-8 cost a replacement character rather than the request. The id is
    // the binding itself, and a resolver that returns none, or one that is not
    // UTF-8, is misconfigured.
    [[nodiscard]] nlohmann::json device_payload() const
    {
        auto device_name = detail::replace_invalid_utf8(device_ids_->device_name());
        if (detail::trim_ascii_whitespace(device_name).empty()) {
            device_name = "Unknown device";
        }
        const auto device_id = device_ids_->device_id();
        if (detail::trim_ascii_whitespace(device_id).empty()) {
            throw configuration_error("The device id resolver returned an empty device id");
        }
        detail::require_utf8_device_id(device_id);

        return nlohmann::json{
            {"deviceName", device_name},
            {"deviceSignature", device_id},
        };
    }

    [[nodiscard]] license post_for_sub_product(std::string_view token,
                                               std::string_view sub_product_id,
                                               const char* action) const
    {
        if (detail::trim_ascii_whitespace(std::string(sub_product_id)).empty()) {
            throw configuration_error("An add-on id is required");
        }

        http_request request;
        request.method = "POST";
        request.url = detail::append_query(
            detail::sub_product_path(options_, sub_product_id, action),
            detail::client_query(options_));
        request.headers = headers("text/plain");
        request.connect_timeout = options_.http_connect_timeout;
        request.request_timeout = options_.http_request_timeout;
        request.body = std::string(token);

        const auto response = transport_->send(request);
        if (response.status_code < 200 || response.status_code >= 300) {
            detail::throw_for_sub_product_problem(response);
        }
        detail::ensure_token_response(response);
        // Not judged against the app's version: the add-on's seat or trial is
        // taken by now, and the license is judged when it is validated.
        return validator_->validate_token_ignoring_release_access(response.body);
    }

    // The license endpoints' failures, as detail::throw_for_problem maps them,
    // except that ReleaseNotCovered is read first: the license is good, just not
    // for this version, and the problem says what it covers, where to upgrade
    // and, on validation, carries the license freshly issued.
    [[noreturn]] void throw_for_license_problem(const http_response& response) const
    {
        if (const auto problem = detail::problem_object(response.body);
            problem && detail::problem_string(*problem, "errorType").value_or("") == "ReleaseNotCovered") {
            throw release_not_covered(*problem);
        }
        detail::throw_for_problem(response);
    }

    [[nodiscard]] release_not_covered_error release_not_covered(const nlohmann::json& problem) const
    {
        std::optional<license> refused;
        if (const auto token = detail::problem_string(problem, "license")) {
            try {
                // Checked like any license this client returns, except against
                // the app's version, which would only refuse it again.
                refused = validator_->validate_token_ignoring_release_access(*token);
            } catch (const std::exception&) {
                // Best effort: the refusal stands without it, and a token that
                // fails verification is not one to hand the app to store.
            }
        }
        auto app_version = detail::problem_string(problem, "appVersion").value_or(detail::app_version_text(options_));
        auto message = detail::problem_string(problem, "detail")
                           .value_or("The license doesn't cover version " + app_version);
        return release_not_covered_error(
            message,
            std::move(refused),
            std::move(app_version),
            detail::release_access_from(problem),
            detail::problem_string(problem, "upgradeUrl"));
    }

    // The headers every request starts from, with x-mb-signing-keys: which of
    // the account's keys this app can verify, for Moonbase to sign what it sends
    // back with one of them. Left out when only a PEM is configured, and Moonbase
    // then signs with the account's RSA key.
    [[nodiscard]] std::map<std::string, std::string> headers(const std::string& content_type = {}) const
    {
        auto result = detail::default_headers(options_, content_type);
        if (!signing_keys_header_.empty()) {
            result["x-mb-signing-keys"] = signing_keys_header_;
        }
        return result;
    }

    licensing_options options_;
    std::shared_ptr<device_id_resolver> device_ids_;
    std::shared_ptr<license_validator> validator_;
    std::shared_ptr<http_transport> transport_;
    std::string signing_keys_header_;
    // Shared, so a copy of this client cannot double the poll rate.
    std::shared_ptr<detail::activation_poll_gate> poll_gate_ =
        std::make_shared<detail::activation_poll_gate>();
};

} // namespace moonbase
