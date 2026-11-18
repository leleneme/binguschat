// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <string_view>

namespace binguschat::core {

// Reports a broken invariant (a bug, not an expected error) and aborts the process. Used where
// continuing would be undefined behavior, such as a thread that cannot be stopped.
[[noreturn]] void fatal(std::string_view message) noexcept;

} // namespace binguschat::core
