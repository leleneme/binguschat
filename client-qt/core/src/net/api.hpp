// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "net/http.hpp"
#include "net/json.hpp"

#include <chrono>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

// The servers' JSON API conventions: request bodies, success bodies and the error envelope
// {"error": {"code", "message", "details"}}.
namespace binguschat::core::net {

struct ValidationIssue {
    std::string field;
    std::string code;
    std::string message;
};

struct ApiError {
    std::string code;
    std::string message;
    std::vector<ValidationIssue> details;
};

// A non-2xx answer. Bodies that are not the error envelope (a proxy's HTML page, say) get the code
// "unexpected_response".
struct ApiProblem {
    int status = 0;
    ApiError error;
    std::optional<std::chrono::seconds> retry_after;
};

// The request never got an answer (HttpError), the answer was an error (ApiProblem), or a success
// body did not have the expected shape (JsonError).
using ApiFailure = std::variant<HttpError, ApiProblem, JsonError>;

template <typename T>
using ApiResult = std::expected<T, ApiFailure>;

// For endpoints that answer with an empty body (204 No Content).
struct NoContent { };

[[nodiscard]] ApiProblem problem_from(const HttpResponse& response);

// Adds Authorization: Bearer <token>.
void authorize(HttpRequest& request, std::string_view token);

// Adds Accept: application/json.
[[nodiscard]] HttpRequest api_request(HttpMethod method, std::string url);

// Adds a JSON body with its content type, and Accept: application/json.
template <typename Body>
[[nodiscard]] HttpRequest api_request(HttpMethod method, std::string url, const Body& body)
{
    HttpRequest request = api_request(method, std::move(url));
    request.headers.push_back({ "Content-Type", "application/json" });
    request.body = to_json(body);
    return request;
}

template <typename T>
[[nodiscard]] ApiResult<T> decode_response(HttpResult result)
{
    if (!result) {
        return std::unexpected { ApiFailure { std::move(result.error()) } };
    }

    if (result->status < 200 || result->status >= 300) {
        return std::unexpected { ApiFailure { problem_from(*result) } };
    }

    if constexpr (std::is_same_v<T, NoContent>) {
        return NoContent { };
    } else {
        auto value = parse_json<T>(result->body);

        if (!value) {
            return std::unexpected { ApiFailure { std::move(value.error()) } };
        }

        return std::move(*value);
    }
}

} // namespace binguschat::core::net
