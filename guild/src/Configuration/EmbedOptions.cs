// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Models;
using FluentValidation;

namespace Binguschat.Guild.Configuration;

public sealed class EmbedOptions : ConfigSection
{
    public bool Enabled { get; set; } = true;

    public int CacheHours { get; set; } = 8;

    // Reads posts on X, which gives link previews nothing itself. Empty: no previews of X.
    public string FxembedApi { get; set; } = "https://api.fxtwitter.com";
}

public sealed class EmbedOptionsValidator : AbstractValidator<EmbedOptions>
{
    public EmbedOptionsValidator()
    {
        RuleFor(options => options.CacheHours).InclusiveBetween(1, 168);
        RuleFor(options => options.FxembedApi).Must(origin => origin.Length == 0 || InputRules.IsCanonicalOrigin(origin))
            .WithMessage("must be an HTTPS origin without a trailing slash, or empty");
    }
}
