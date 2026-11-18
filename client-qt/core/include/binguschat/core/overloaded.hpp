// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

namespace binguschat::core {

// Builds one visitor from several lambdas, for std::visit over message variants. A variant
// alternative without a matching lambda is a compile error, so every handler covers every message.
template <typename... Handlers>
struct Overloaded : Handlers... {
    using Handlers::operator()...;
};

} // namespace binguschat::core
