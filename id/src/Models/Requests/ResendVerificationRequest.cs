// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models;
using FluentValidation;

namespace Binguschat.Id.Models.Requests;

/// <summary>Requests another code without disclosing whether the address has an account.</summary>
/// <param name="Email">The address to which a verification code may be sent.</param>
public sealed record ResendVerificationRequest(string? Email)
{
    public override string ToString() => "ResendVerificationRequest[address redacted]";
}

public sealed class ResendVerificationValidator : AbstractValidator<ResendVerificationRequest>
{
    public ResendVerificationValidator()
    {
        RuleFor(request => request.Email)
            .Mailbox();
    }
}
