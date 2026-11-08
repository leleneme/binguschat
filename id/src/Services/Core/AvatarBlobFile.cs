// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Services.Core;

/// <summary>A recognized avatar file or a temporary file with a known publication target.</summary>
public sealed record AvatarBlobFile(string Id, string TargetId, bool Temporary);
