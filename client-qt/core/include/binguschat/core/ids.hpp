// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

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
