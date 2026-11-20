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

HttpErrorKind error_kind(CURLcode code, bool too_large)
{
    switch (code) {
    case CURLE_COULDNT_RESOLVE_HOST:
    case CURLE_COULDNT_RESOLVE_PROXY:
        return HttpErrorKind::RESOLVE;
    case CURLE_COULDNT_CONNECT:
        return HttpErrorKind::CONNECT;
    case CURLE_OPERATION_TIMEDOUT:
        return HttpErrorKind::TIMEOUT;
    case CURLE_SSL_CONNECT_ERROR:
    case CURLE_PEER_FAILED_VERIFICATION:
    case CURLE_SSL_CERTPROBLEM:
    case CURLE_SSL_CIPHER:
    case CURLE_SSL_CACERT_BADFILE:
    case CURLE_SSL_ISSUER_ERROR:
    case CURLE_SSL_PINNEDPUBKEYNOTMATCH:
    case CURLE_SSL_INVALIDCERTSTATUS:
    case CURLE_SSL_CRL_BADFILE:
        return HttpErrorKind::TLS;
    case CURLE_FILESIZE_EXCEEDED:
        return HttpErrorKind::TOO_LARGE;
    case CURLE_WRITE_ERROR:
        return too_large ? HttpErrorKind::TOO_LARGE : HttpErrorKind::NETWORK;
    case CURLE_URL_MALFORMAT:
    case CURLE_UNSUPPORTED_PROTOCOL:
        return HttpErrorKind::INVALID_REQUEST;
    default:
        return HttpErrorKind::NETWORK;
    }
}

std::vector<HttpHeader> response_headers(CURL* easy)
{
    std::vector<HttpHeader> headers;
    curl_header* previous = nullptr;

    // Request -1: only the final response's headers, not those of interim (1xx) responses.
    while (curl_header* header = curl_easy_nextheader(easy, CURLH_HEADER, -1, previous)) {
        headers.push_back({ header->name, header->value });
        previous = header;
    }

    return headers;
}

long milliseconds(std::chrono::milliseconds value)
{
    return std::chrono::duration_cast<std::chrono::duration<long, std::milli>>(value).count();
}

} // namespace binguschat::core::net::curl
