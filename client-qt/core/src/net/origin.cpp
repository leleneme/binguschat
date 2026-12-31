// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "net/origin.hpp"

#include "net/curl.hpp"

#include "binguschat/core/fatal.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <ranges>

#if defined(_WIN32)
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

namespace binguschat::core::net {

namespace {

    constexpr std::size_t MAX_ORIGIN_LENGTH = 512;

    bool is_ascii(std::string_view text)
    {
        return std::ranges::all_of(text, [](char c) { return static_cast<unsigned char>(c) < 0x80; });
    }

    bool is_alnum(char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    }

    // Lowercase DNS names: labels of 1-63 letters, digits and inner hyphens; 253 characters at most.
    bool is_dns_name(std::string_view host)
    {
        if (host.empty() || host.size() > 253) {
            return false;
        }

        for (auto part : std::views::split(host, '.')) {
            std::string_view label { part.begin(), part.end() };

            if (label.empty() || label.size() > 63 || !is_alnum(label.front()) || !is_alnum(label.back())) {
                return false;
            }

            if (!std::ranges::all_of(label, [](char c) { return is_alnum(c) || c == '-'; })) {
                return false;
            }
        }

        return true;
    }

    bool is_ipv6_literal(std::string_view host)
    {
        return host.size() > 2 && host.front() == '[' && host.back() == ']'
            && std::ranges::all_of(host.substr(1, host.size() - 2), [](char c) {
                   return std::isxdigit(static_cast<unsigned char>(c)) != 0 || c == ':' || c == '.';
               });
    }

    std::string lowercase(std::string text)
    {
        std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    }

} // namespace

bool is_loopback(std::string_view host)
{
    return host == "localhost" || host == "127.0.0.1" || host == "[::1]";
}

bool is_public_address(const std::string& address)
{
    auto public_v4 = [](const std::uint8_t* b) {
        return b[0] != 0 && b[0] != 10 && b[0] != 127 && b[0] < 224 && !(b[0] == 100 && (b[1] & 0xC0) == 64) && !(b[0] == 169 && b[1] == 254)
            && !(b[0] == 172 && (b[1] & 0xF0) == 16) && !(b[0] == 192 && b[1] == 168);
    };

    std::array<std::uint8_t, 16> bytes { };

    if (inet_pton(AF_INET, address.c_str(), bytes.data()) == 1) {
        return public_v4(bytes.data());
    }

    if (inet_pton(AF_INET6, address.c_str(), bytes.data()) != 1) {
        return false;
    }

    auto starts_with = [&](std::initializer_list<std::uint8_t> prefix) { return std::ranges::starts_with(bytes, prefix); };

    // IPv4 addresses written as IPv6: mapped, and through a NAT64.
    if (starts_with({ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF }) || starts_with({ 0, 0x64, 0xFF, 0x9B, 0, 0, 0, 0, 0, 0, 0, 0 })) {
        return public_v4(bytes.data() + 12);
    }

    // 2000::/3 is all of the public internet.
    return (bytes[0] & 0xE0) == 0x20;
}

std::expected<std::string, std::string> canonical_origin(std::string_view input, OriginPolicy policy)
{
    if (input.empty() || input.size() > MAX_ORIGIN_LENGTH) {
        return std::unexpected { std::string { "an origin must be between 1 and 512 characters" } };
    }

    if (!is_ascii(input)) {
        return std::unexpected { std::string { "an origin must be ASCII; enter international names in xn-- form" } };
    }

    std::string text { input };

    if (!text.contains("://")) {
        text.insert(0, "https://");
    }

    curl::ensure_initialized();
    curl::Url url { curl_url() };

    if (!url) {
        fatal("out of memory parsing a URL");
    }

    if (curl_url_set(url.get(), CURLUPART_URL, text.c_str(), 0) != CURLUE_OK) {
        return std::unexpected { std::format("'{}' is not a valid address", input) };
    }

    if (curl::url_part(url.get(), CURLUPART_USER) || curl::url_part(url.get(), CURLUPART_QUERY)
        || curl::url_part(url.get(), CURLUPART_FRAGMENT)) {
        return std::unexpected { std::string { "an origin cannot contain a user name, query or fragment" } };
    }

    if (auto path = curl::url_part(url.get(), CURLUPART_PATH); path && *path != "/" && !path->empty()) {
        return std::unexpected { std::string { "an origin cannot contain a path" } };
    }

    std::string scheme = lowercase(curl::url_part(url.get(), CURLUPART_SCHEME).value_or(""));
    std::string host = lowercase(curl::url_part(url.get(), CURLUPART_HOST).value_or(""));

    if (!is_dns_name(host) && !is_ipv6_literal(host)) {
        return std::unexpected { std::format("'{}' is not a valid host name", host) };
    }

    bool insecure_allowed = policy.allow_loopback_http && scheme == "http" && is_loopback(host);

    if (scheme != "https" && !insecure_allowed) {
        return std::unexpected { std::string { "an origin must use https" } };
    }

    std::string origin = std::format("{}://{}", scheme, host);
    auto port = curl::url_part(url.get(), CURLUPART_PORT);
    bool default_port = port && ((scheme == "https" && *port == "443") || (scheme == "http" && *port == "80"));

    if (port && !default_port) {
        origin += ":" + *port;
    }

    return origin;
}

bool is_canonical_origin(std::string_view value, OriginPolicy policy)
{
    // Canonical means the normalized form is the input itself, scheme included.
    auto normalized = canonical_origin(value, policy);
    return normalized && *normalized == value;
}

} // namespace binguschat::core::net
