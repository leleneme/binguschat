// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models.Responses;

namespace Binguschat.Id.Models;

public sealed record DataExportResult(DataExportResponse Export, byte[]? Content)
{
    public override string ToString() => "DataExportResult[private data redacted]";
}
