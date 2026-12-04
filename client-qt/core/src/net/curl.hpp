// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "net/http.hpp"

#include <curl/curl.h>

#include <chrono>
#include <memory>
#include <optional>
#include <string>

// Ownership wrappers for libcurl handles. Internal to the network layer.
namespace binguschat::core::net::curl {

struct EasyDeleter {
    void operator()(CURL* handle) const noexcept
    {
        curl_easy_cleanup(handle);
    }
};

struct MultiDeleter {
    void operator()(CURLM* handle) const noexcept
    {
        curl_multi_cleanup(handle);
    }
};

struct ListDeleter {
    void operator()(curl_slist* list) const noexcept
    {
        curl_slist_free_all(list);
    }
};

struct UrlDeleter {
    void operator()(CURLU* handle) const noexcept
    {
        curl_url_cleanup(handle);
    }
};

using Easy = std::unique_ptr<CURL, EasyDeleter>;
using Multi = std::unique_ptr<CURLM, MultiDeleter>;
using List = std::unique_ptr<curl_slist, ListDeleter>;
using Url = std::unique_ptr<CURLU, UrlDeleter>;

// Initializes libcurl once per process; fatal if it cannot.
void ensure_initialized();

// One DNS and TLS session cache for every handle in the process, so a reconnect or a new socket to
// a known host starts faster. Safe to use from any thread.
[[nodiscard]] CURLSH* shared_cache();

// Appends a line to a header list; fatal if out of memory.
void append(List& list, const std::string& line);

// One part of a parsed URL, or nullopt if the URL has no such part.
[[nodiscard]] std::optional<std::string> url_part(CURLU* url, CURLUPart part);

// What a failed transfer's code means to callers; `too_large` when our write callback refused data
// because of a size limit.
[[nodiscard]] HttpErrorKind error_kind(CURLcode code, bool too_large);

// The final response's headers (not those of interim 1xx responses).
[[nodiscard]] std::vector<HttpHeader> response_headers(CURL* easy);

// curl takes long milliseconds; the duration's own count type differs between platforms.
[[nodiscard]] long milliseconds(std::chrono::milliseconds value);

} // namespace binguschat::core::net::curl
