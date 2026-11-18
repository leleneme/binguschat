// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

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
