// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <chrono>

namespace binguschat::core {

// Every blocking call in the core takes a deadline on this monotonic clock.
using Clock = std::chrono::steady_clock;
using Deadline = Clock::time_point;

// Points in real time that come from servers (expiry dates, deadlines), to the millisecond.
using WallTime = std::chrono::sys_time<std::chrono::milliseconds>;

} // namespace binguschat::core
