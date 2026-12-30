// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat_voice.h"

namespace binguschat::voice {

void set_log(BvLogCallback callback) noexcept;
void log(BvLogLevel level, const char* message) noexcept;

} // namespace binguschat::voice
