// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net/curl.hpp"

#include "binguschat/core/fatal.hpp"

#include <format>
#include <mutex>

namespace binguschat::core::net::curl {

void ensure_initialized()
{
    static std::once_flag once;

    std::call_once(once, [] {
        if (CURLcode code = curl_global_init(CURL_GLOBAL_DEFAULT); code != CURLE_OK) {
            fatal(std::format("libcurl initialization failed: {}", curl_easy_strerror(code)));
        }
    });
}

void append(List& list, const std::string& line)
{
    curl_slist* extended = curl_slist_append(list.get(), line.c_str());

    if (extended == nullptr) {
        fatal("out of memory building an HTTP header list");
    }

    // On success curl_slist_append returns the same head, or a new one if the list was empty.
    static_cast<void>(list.release());
    list.reset(extended);
}

std::optional<std::string> url_part(CURLU* url, CURLUPart part)
{
    char* value = nullptr;

    if (curl_url_get(url, part, &value, 0) != CURLUE_OK || value == nullptr) {
        return std::nullopt;
    }

    std::string copy { value };
    curl_free(value);
    return copy;
}

} // namespace binguschat::core::net::curl
