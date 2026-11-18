// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net/http.hpp"

#include <algorithm>
#include <cctype>

namespace binguschat::core::net {

namespace {

    bool equal_ignoring_case(std::string_view left, std::string_view right)
    {
        return std::ranges::equal(left, right, [](unsigned char a, unsigned char b) {
            return std::tolower(a) == std::tolower(b);
        });
    }

} // namespace

std::optional<std::string_view> HttpResponse::header(std::string_view name) const
{
    for (const auto& header : headers) {
        if (equal_ignoring_case(header.name, name)) {
            return header.value;
        }
    }

    return std::nullopt;
}

std::string_view to_string(HttpErrorKind kind) noexcept
{
    switch (kind) {
    case HttpErrorKind::INVALID_REQUEST:
        return "invalid request";
    case HttpErrorKind::INSECURE_URL:
        return "insecure URL";
    case HttpErrorKind::RESOLVE:
        return "could not resolve host";
    case HttpErrorKind::CONNECT:
        return "could not connect";
    case HttpErrorKind::TLS:
        return "TLS failure";
    case HttpErrorKind::TIMEOUT:
        return "timed out";
    case HttpErrorKind::NETWORK:
        return "network failure";
    case HttpErrorKind::TOO_LARGE:
        return "response too large";
    case HttpErrorKind::CANCELLED:
        return "cancelled";
    case HttpErrorKind::SHUTDOWN:
        return "shut down";
    }

    return "unknown";
}

} // namespace binguschat::core::net
