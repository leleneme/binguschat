// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using FluentValidation;

namespace Binguschat.Id.Configuration;

public sealed class WebOptions : ConfigSection
{
    public bool Enabled { get; set; } = true;
    public string KeyDirectory { get; set; } = "../data/web-keys";
}

public sealed class WebOptionsValidator : AbstractValidator<WebOptions>
{
    public WebOptionsValidator()
    {
        RuleFor(options => options.KeyDirectory)
            .Must(path => !string.IsNullOrWhiteSpace(path) && !path.Contains('\0'))
            .WithMessage("must be a valid Data Protection key directory");
    }
}
