// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <expected>
#include <string>
#include <string_view>

// Canonical origins (ID spec §4): "https://" + a lowercase ASCII host + an optional non-default
// port, and nothing else. Servers compare them as exact strings, so the client must produce exactly
// the same spelling.
namespace binguschat::core::net {

struct OriginPolicy {
    // Also accept http:// with loopback hosts. Only for tests against local fake servers: real ID
    // and guild servers reject non-HTTPS origins.
    bool allow_loopback_http = false;
};

// Turns what a user typed ("Guild.Example", "https://guild.example:443/") into the canonical origin,
// or explains why it cannot be one. A missing scheme means https. Hosts must be ASCII; international
// names have to be entered in their xn-- form.
[[nodiscard]] std::expected<std::string, std::string> canonical_origin(std::string_view input, OriginPolicy policy);

// True for the hosts that reach this machine itself, as they appear in a URL.
[[nodiscard]] bool is_loopback(std::string_view host);

// Whether an IP address, as text, is out on the internet: not this computer, a private or local
// network, or multicast. False for anything that is not an address.
[[nodiscard]] bool is_public_address(const std::string& address);

// True only if the value is already exactly canonical, as servers require in documents and claims.
[[nodiscard]] bool is_canonical_origin(std::string_view value, OriginPolicy policy);

} // namespace binguschat::core::net
