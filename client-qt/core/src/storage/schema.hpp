// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "storage/sqlite.hpp"

namespace binguschat::core::storage {

// Brings the database up to the schema this build knows, one migration per transaction, tracked in
// PRAGMA user_version. Refuses databases written by a newer client.
DbResult<void> migrate(Database& database);

// The schema version this build migrates to.
[[nodiscard]] int schema_version() noexcept;

} // namespace binguschat::core::storage
