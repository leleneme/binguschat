// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <string_view>

namespace binguschat::core {

// Reports a broken invariant (a bug, not an expected error) and aborts the process. Used where
// continuing would be undefined behavior, such as a thread that cannot be stopped.
[[noreturn]] void fatal(std::string_view message) noexcept;

} // namespace binguschat::core
