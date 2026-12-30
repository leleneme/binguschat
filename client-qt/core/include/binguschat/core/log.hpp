// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <filesystem>
#include <string_view>

namespace binguschat::core {

// Every line goes to stdout, and to the file once one is open. Thread-safe. People send these files
// around: never log tokens, passwords or messages.
void log_info(std::string_view message);
void log_warning(std::string_view message);
void log_error(std::string_view message);

// Appends to the file, or starts it over when it has grown large. False when it cannot be written.
bool open_log_file(const std::filesystem::path& path);

} // namespace binguschat::core
