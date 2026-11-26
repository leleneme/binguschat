// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <algorithm>
#include <chrono>

namespace binguschat::core::detail {

// The wait before retry number `step` (0 for the first): `first`, doubled per step, never more
// than `cap`.
struct Backoff {
    std::chrono::milliseconds first;
    std::chrono::milliseconds cap;
    int max_doublings;

    [[nodiscard]] constexpr std::chrono::milliseconds delay(int step) const
    {
        int doublings = std::clamp(step, 0, max_doublings);
        return std::min<std::chrono::milliseconds>(first * (1 << doublings), cap);
    }
};

} // namespace binguschat::core::detail
