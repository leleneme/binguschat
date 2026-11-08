// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models;
using FluentValidation;

namespace Binguschat.Id.Models.Requests;

public sealed record PasswordResetRequest(string? Login)
{
    public override string ToString() => "PasswordResetRequest[credentials redacted]";
}

public sealed class PasswordResetRequestValidator : AbstractValidator<PasswordResetRequest>
{
    public PasswordResetRequestValidator()
    {
        RuleFor(request => request.Login)
            .Cascade(CascadeMode.Stop)
            .NotNull()
            .Must(value => InputRules.IsLogin(value!))
            .WithMessage("must be a username or ASCII mailbox address");
    }
}
