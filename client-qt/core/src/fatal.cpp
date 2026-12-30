// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "binguschat/core/fatal.hpp"

#include "binguschat/core/log.hpp"

#include <cstdlib>
#include <format>

namespace binguschat::core {

void fatal(std::string_view message) noexcept
{
    log_error(std::format("fatal: {}", message));
    std::abort();
}

} // namespace binguschat::core
