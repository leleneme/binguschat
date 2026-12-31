// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "net/api.hpp"

#include <algorithm>
#include <charconv>
#include <format>

namespace binguschat::core::net {

namespace detail {

    // Named namespace, not anonymous: see the note in json.hpp.
    struct ErrorEnvelope {
        ApiError error;
    };

} // namespace detail

namespace {

    std::optional<std::chrono::seconds> retry_after(const HttpResponse& response)
    {
        auto header = response.header("Retry-After");

        if (!header) {
            return std::nullopt;
        }

        // Only the delay-seconds form; the servers never send an HTTP date.
        long long seconds = 0;
        auto [end, error] = std::from_chars(header->data(), header->data() + header->size(), seconds);

        if (error != std::errc { } || end != header->data() + header->size() || seconds < 0) {
            return std::nullopt;
        }

        constexpr long long MAX_SECONDS = 24 * 60 * 60;
        return std::chrono::seconds { std::min(seconds, MAX_SECONDS) };
    }

} // namespace

std::string query_escape(std::string_view text)
{
    std::string escaped;

    for (char c : text) {
        auto byte = static_cast<unsigned char>(c);
        bool unreserved = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') || c == '-'
            || c == '.' || c == '_' || c == '~';

        escaped += unreserved ? std::string(1, c) : std::format("%{:02X}", byte);
    }

    return escaped;
}

ApiProblem problem_from(const HttpResponse& response)
{
    ApiProblem problem { .status = response.status, .error = { }, .retry_after = retry_after(response) };

    if (auto envelope = parse_json<detail::ErrorEnvelope>(response.body)) {
        problem.error = std::move(envelope->error);
    } else {
        problem.error.code = "unexpected_response";
        problem.error.message = std::format("HTTP {} without an API error body", response.status);
    }

    return problem;
}

void authorize(HttpRequest& request, std::string_view token)
{
    request.headers.push_back({ "Authorization", std::format("Bearer {}", token) });
}

HttpRequest api_request(HttpMethod method, std::string url)
{
    HttpRequest request;
    request.method = method;
    request.url = std::move(url);
    request.headers.push_back({ "Accept", "application/json" });
    return request;
}

} // namespace binguschat::core::net
