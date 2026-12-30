// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "log.hpp"

#include <atomic>

namespace binguschat::voice {

namespace {

    std::atomic<BvLogCallback> log_callback { nullptr };

} // namespace

void set_log(BvLogCallback callback) noexcept
{
    log_callback = callback;
}

void log(BvLogLevel level, const char* message) noexcept
{
    if (const BvLogCallback callback = log_callback) {
        callback(level, message);
    }
}

} // namespace binguschat::voice
