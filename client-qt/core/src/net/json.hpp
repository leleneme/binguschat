// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "binguschat/core/fatal.hpp"

#include <glaze/glaze.hpp>

#include <expected>
#include <format>
#include <string>
#include <utility>

// JSON through Glaze. Structs map field by field with no extra code: member names are already
// snake_case, like the servers' JSON.
//
// Types read or written must not be in an anonymous namespace: Glaze takes member names from the
// compiler's view of the type, which Clang cannot provide for types without linkage.
namespace binguschat::core::net {

struct JsonError {
    std::string message;
};

// Unknown keys are skipped, so servers can add fields without breaking older clients. Missing keys
// are errors unless the member is optional (std::optional, or another nullable type).
inline constexpr glz::opts JSON_READ_OPTIONS { .error_on_unknown_keys = false, .error_on_missing_keys = true };

template <typename T>
[[nodiscard]] std::expected<T, JsonError> parse_json(const std::string& text)
{
    T value { };

    if (auto error = glz::read<JSON_READ_OPTIONS>(value, text)) {
        return std::unexpected { JsonError { glz::format_error(error, text) } };
    }

    return value;
}

// Writing our own structs only fails if memory runs out.
template <typename T>
[[nodiscard]] std::string to_json(const T& value)
{
    auto json = glz::write_json(value);

    if (!json) {
        fatal(std::format("could not write JSON: {}", glz::format_error(json.error())));
    }

    return std::move(*json);
}

} // namespace binguschat::core::net
