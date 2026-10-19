// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models;
using FluentValidation;

namespace Binguschat.Id.Models.Requests;

/// <summary>Credentials for username or verified-email login.</summary>
/// <param name="Login">Username or verified email address, matched without ASCII letter case.</param>
/// <param name="Password">The existing password, preserved without trimming.</param>
public sealed record LoginRequest(string? Login, string? Password)
{
    public override string ToString() => "LoginRequest[credentials redacted]";
}

public sealed class LoginValidator : AbstractValidator<LoginRequest>
{
    public LoginValidator()
    {
        RuleFor(request => request.Login)
            .Cascade(CascadeMode.Stop)
            .NotNull()
            .Must(value => InputRules.IsLogin(value!))
            .WithMessage("must be a username or single ASCII mailbox address");

        RuleFor(request => request.Password)
            .Cascade(CascadeMode.Stop)
            .NotNull()
            .Must(value => InputRules.ValidUnicode(value!) && InputRules.Length(value!) <= 1024)
            .WithMessage("must contain valid Unicode and at most 1024 code points");
    }
}
