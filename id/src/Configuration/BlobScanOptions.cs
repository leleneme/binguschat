// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using FluentValidation;

namespace Binguschat.Id.Configuration;

public sealed class BlobScanOptions : ConfigSection
{
    public bool Enabled { get; set; } = true;
    public int IntervalSeconds { get; set; } = 30;
    public int BatchSize { get; set; } = 200;
    public int GraceHours { get; set; } = 24;
}

public sealed class BlobScanOptionsValidator : AbstractValidator<BlobScanOptions>
{
    public BlobScanOptionsValidator()
    {
        RuleFor(options => options.IntervalSeconds).InclusiveBetween(10, 86400);
        RuleFor(options => options.BatchSize).InclusiveBetween(1, 1000);
        RuleFor(options => options.GraceHours).InclusiveBetween(1, 8760);
    }
}
