// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using FluentValidation;

namespace Binguschat.Id.Configuration;

public sealed class RetentionOptions : ConfigSection
{
    public bool Enabled { get; set; } = true;
    public int IntervalSeconds { get; set; } = 300;
    public int BatchSize { get; set; } = 100;
    public int AbandonedUnverifiedDays { get; set; } = 30;
}

public sealed class RetentionOptionsValidator : AbstractValidator<RetentionOptions>
{
    public RetentionOptionsValidator()
    {
        RuleFor(options => options.IntervalSeconds).InclusiveBetween(10, 86400);
        RuleFor(options => options.BatchSize).InclusiveBetween(1, 1000);
        RuleFor(options => options.AbandonedUnverifiedDays).InclusiveBetween(1, 3650);
    }
}
