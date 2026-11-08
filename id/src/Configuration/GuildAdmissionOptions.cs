// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models;
using FluentValidation;

namespace Binguschat.Id.Configuration;

public sealed class GuildAdmissionOptions : ConfigSection
{
    public bool Enabled { get; set; } = true;
    public string Mode { get; set; } = "open";
    public List<string> AllowedGuilds { get; set; } = [];
    public List<string> BlockedGuilds { get; set; } = [];
}

public sealed class GuildAdmissionOptionsValidator : AbstractValidator<GuildAdmissionOptions>
{
    public GuildAdmissionOptionsValidator()
    {
        RuleFor(policy => policy.Mode)
            .Must(mode => mode is "open" or "allowlist")
            .WithMessage("must be open or allowlist");

        RuleFor(policy => policy.AllowedGuilds)
            .Must(origins => origins is not null && origins.Count <= 1000)
            .WithMessage("must contain at most 1000 canonical guild origins");

        RuleFor(policy => policy.BlockedGuilds)
            .Must(origins => origins is not null && origins.Count <= 1000)
            .WithMessage("must contain at most 1000 canonical guild origins");

        RuleForEach(policy => policy.AllowedGuilds)
            .Must(InputRules.IsCanonicalOrigin)
            .WithMessage("must be a canonical HTTPS origin");

        RuleForEach(policy => policy.BlockedGuilds)
            .Must(InputRules.IsCanonicalOrigin)
            .WithMessage("must be a canonical HTTPS origin");
    }
}
