// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models;
using FluentValidation;

namespace Binguschat.Id.Models.Requests;

public sealed record GuildAdmissionRequest(string? Guild, string? Challenge)
{
    public override string ToString() => "GuildAdmissionRequest[credentials redacted]";
}

public sealed class GuildAdmissionValidator : AbstractValidator<GuildAdmissionRequest>
{
    public GuildAdmissionValidator()
    {
        RuleFor(request => request.Guild)
            .Must(InputRules.IsCanonicalOrigin)
            .WithMessage("must be a canonical HTTPS origin without a trailing slash or explicit port 443");

        RuleFor(request => request.Challenge)
            .Must(value => value is { Length: 43 } && InputRules.Invite().IsMatch(value) &&
                "AEIMQUYcgkosw048".Contains(value[^1]))
            .WithMessage("must be the canonical unpadded base64url encoding of a 32-byte challenge");
    }
}
