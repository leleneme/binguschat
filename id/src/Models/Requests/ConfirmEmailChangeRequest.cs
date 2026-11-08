// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models;
using FluentValidation;

namespace Binguschat.Id.Models.Requests;

public sealed record ConfirmEmailChangeRequest(string? Token)
{
    public override string ToString() => "ConfirmEmailChangeRequest[credentials redacted]";
}

public sealed class ConfirmEmailChangeRequestValidator : AbstractValidator<ConfirmEmailChangeRequest>
{
    public ConfirmEmailChangeRequestValidator()
    {
        RuleFor(request => request.Token)
            .Cascade(CascadeMode.Stop)
            .NotNull()
            .Must(value => InputRules.Invite().IsMatch(value!))
            .WithMessage("must be a 256-bit base64url token");
    }
}
