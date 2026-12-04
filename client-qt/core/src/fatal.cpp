// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "binguschat/core/fatal.hpp"

#include <cstdio>
#include <cstdlib>

namespace binguschat::core {

void fatal(std::string_view message) noexcept
{
    std::fprintf(stderr, "binguschat: fatal: %.*s\n", static_cast<int>(message.size()), message.data());
    std::fflush(stderr);
    std::abort();
}

} // namespace binguschat::core
