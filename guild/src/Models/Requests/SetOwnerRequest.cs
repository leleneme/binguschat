// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Models;
using FluentValidation;

namespace Binguschat.Guild.Models.Requests;

public sealed record SetOwnerRequest(string? Issuer, Guid Subject, bool Replace = false);

public sealed class SetOwnerRequestValidator : AbstractValidator<SetOwnerRequest>
{
    public SetOwnerRequestValidator()
    {
        RuleFor(request => request.Issuer).Must(InputRules.IsCanonicalOrigin)
            .WithMessage("must be a canonical HTTPS issuer origin");
        RuleFor(request => request.Subject).NotEmpty();
    }
}
