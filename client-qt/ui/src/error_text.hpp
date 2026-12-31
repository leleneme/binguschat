// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <binguschat/core/core.hpp>

#include <QString>

#include <string>

namespace binguschat::ui {

// The client's own text for an error code of the servers or the core; empty for one it does not know.
[[nodiscard]] QString error_text(const std::string& code);

// Names the refused fields when there are any. An unknown code shows the message that came with it.
[[nodiscard]] QString error_text(const core::Failure& failure);

} // namespace binguschat::ui
