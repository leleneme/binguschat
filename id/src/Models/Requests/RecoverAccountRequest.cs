// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models;
using FluentValidation;

namespace Binguschat.Id.Models.Requests;

public sealed record RecoverAccountRequest(string? Username, string? RecoveryCode, string? NewPassword)
{
    public override string ToString() => "RecoverAccountRequest[credentials redacted]";
}

public sealed class RecoverAccountRequestValidator : AbstractValidator<RecoverAccountRequest>
{
    public RecoverAccountRequestValidator()
    {
        RuleFor(request => request.Username)
            .Cascade(CascadeMode.Stop)
            .NotNull()
            .Must(value => InputRules.Username().IsMatch(value!))
            .WithMessage("must be a valid username");

        RuleFor(request => request.RecoveryCode)
            .Cascade(CascadeMode.Stop)
            .NotNull()
            .Must(value => InputRules.Invite().IsMatch(value!))
            .WithMessage("must be a 256-bit base64url credential");

        RuleFor(request => request.NewPassword)
            .Cascade(CascadeMode.Stop)
            .NotNull()
            .Must(value => InputRules.ValidUnicode(value!) && InputRules.Length(value!) is >= 15 and <= 1024)
            .WithMessage("must contain 15–1024 valid Unicode code points");
    }
}
