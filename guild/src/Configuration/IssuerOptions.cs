// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using Binguschat.Guild.Models;
using FluentValidation;

namespace Binguschat.Guild.Configuration;

public sealed class IssuerOptions : ConfigSection
{
    public string Mode { get; set; } = "open";
    public List<string> Allowed { get; set; } = [];
    public List<string> Blocked { get; set; } = [];

    // Private deployments only: these issuers may resolve to addresses inside PrivateNetworks.
    public List<string> PrivateOrigins { get; set; } = [];
    public List<string> PrivateNetworks { get; set; } = [];

    public List<PinnedIssuer> Pinned { get; set; } = [];
}

public sealed class PinnedIssuer : ConfigSection
{
    public string Origin { get; set; } = "";

    // RFC 7638 thumbprints, exactly as published in the issuer's discovery `kid` values.
    public List<string> Keys { get; set; } = [];
}

public sealed class SessionOptions : ConfigSection
{
    public int IdentityGraceDays { get; set; } = 7;
}

public sealed class IssuerOptionsValidator : AbstractValidator<IssuerOptions>
{
    public IssuerOptionsValidator()
    {
        RuleFor(options => options.Mode).Must(mode => mode is "open" or "allowlist")
            .WithMessage("must be open or allowlist");

        RuleFor(options => options.Allowed).Must(BeOrigins).WithMessage("must contain at most 1000 canonical HTTPS origins");
        RuleFor(options => options.Blocked).Must(BeOrigins).WithMessage("must contain at most 1000 canonical HTTPS origins");
        RuleFor(options => options.PrivateOrigins).Must(BeOrigins).WithMessage("must contain at most 1000 canonical HTTPS origins");

        RuleFor(options => options.PrivateNetworks)
            .Must(networks => networks.Count <= 100 && networks.All(network => IPNetwork.TryParse(network, out _)))
            .WithMessage("must contain at most 100 CIDR networks");

        RuleFor(options => options.Pinned)
            .Must(pins => pins.Count <= 1000 && pins.Select(pin => pin.Origin).Distinct(StringComparer.Ordinal).Count() == pins.Count)
            .WithMessage("must contain at most 1000 entries with distinct origins");
        RuleForEach(options => options.Pinned).ChildRules(pin =>
        {
            pin.RuleFor(item => item.Origin).Must(InputRules.IsCanonicalOrigin).WithMessage("must be a canonical HTTPS origin");
            pin.RuleFor(item => item.Keys)
                .Must(keys => keys.Count is >= 1 and <= 8 && keys.All(key => key.Length == 43 && InputRules.IsBase64Url(key)))
                .WithMessage("must list 1 to 8 key thumbprints");
        });
    }

    private static bool BeOrigins(List<string> origins) => origins.Count <= 1000 && origins.All(InputRules.IsCanonicalOrigin);
}
