// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat/core/time.hpp"

#include <optional>
#include <string_view>

namespace binguschat::core::net {

// Parses the RFC 3339 timestamps the servers send ("2026-11-18T12:34:56.1234567+00:00" or with
// "Z"), truncating to milliseconds. Returns nullopt for anything else.
[[nodiscard]] std::optional<WallTime> parse_timestamp(std::string_view text);

} // namespace binguschat::core::net
