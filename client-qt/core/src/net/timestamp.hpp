// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "binguschat/core/time.hpp"

#include <optional>
#include <string_view>

namespace binguschat::core::net {

// Parses the RFC 3339 timestamps the servers send ("2026-11-18T12:34:56.1234567+00:00" or with
// "Z"), truncating to milliseconds. Returns nullopt for anything else.
[[nodiscard]] std::optional<WallTime> parse_timestamp(std::string_view text);

} // namespace binguschat::core::net
