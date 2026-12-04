// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <compare>
#include <cstdint>

namespace binguschat::core {

// Identifies a command so its result can be matched to it, or discarded after cancellation.
struct RequestId {
    std::uint64_t value = 0;

    friend auto operator<=>(const RequestId&, const RequestId&) = default;
};

} // namespace binguschat::core
