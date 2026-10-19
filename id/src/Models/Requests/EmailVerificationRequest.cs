// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models;
using FluentValidation;

namespace Binguschat.Id.Models.Requests;

/// <summary>An email address and the code sent to its inbox.</summary>
/// <param name="Email">The address awaiting verification.</param>
/// <param name="Code">Eight decimal digits, sent as a string to preserve leading zeros.</param>
public sealed record EmailVerificationRequest(string? Email, string? Code)
{
    public override string ToString() => "EmailVerificationRequest[credentials redacted]";
}

public sealed class EmailVerificationValidator : AbstractValidator<EmailVerificationRequest>
{
    public EmailVerificationValidator()
    {
        RuleFor(request => request.Email)
            .Mailbox();

        RuleFor(request => request.Code)
            .Cascade(CascadeMode.Stop)
            .NotNull()
            .Must(value => InputRules.Code().IsMatch(value!))
            .WithMessage("must contain eight digits");
    }
}
