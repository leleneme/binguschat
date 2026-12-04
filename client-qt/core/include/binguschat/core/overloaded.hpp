// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

namespace binguschat::core {

// Builds one visitor from several lambdas, for std::visit over message variants. A variant
// alternative without a matching lambda is a compile error, so every handler covers every message.
template <typename... Handlers>
struct Overloaded : Handlers... {
    using Handlers::operator()...;
};

} // namespace binguschat::core
