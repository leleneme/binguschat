// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models;
using FluentValidation;

namespace Binguschat.Id.Models.Requests;

/// <summary>Credentials and optional invitation used to create an account.</summary>
/// <param name="Username">2–32 ASCII letters, digits, or underscores; normalized to lowercase.</param>
/// <param name="Password">8–1024 Unicode code points; preserved without trimming.</param>
/// <param name="Email">Optional ASCII mailbox address; when given, it must be verified before guild admission.</param>
/// <param name="Invite">Optional invitation code; required when registration is invite-only.</param>
public sealed record RegistrationRequest(
    string? Username,
    string? Password,
    string? Email,
    string? Invite)
{
    public override string ToString() => "RegistrationRequest[credentials redacted]";
}

public sealed class RegistrationValidator : AbstractValidator<RegistrationRequest>
{
    public RegistrationValidator()
    {
        RuleFor(request => request.Username)
            .Cascade(CascadeMode.Stop)
            .NotNull()
            .Must(value => InputRules.Username().IsMatch(value!))
            .WithMessage("must contain 2–32 ASCII letters, digits, or underscores");

        RuleFor(request => request.Password)
            .Cascade(CascadeMode.Stop)
            .NotNull()
            .Must(value => InputRules.ValidUnicode(value!))
            .WithMessage("must contain valid Unicode")
            .Must(value => InputRules.Length(value!) is >= 8 and <= 1024)
            .WithMessage("must contain 8–1024 Unicode code points");

        RuleFor(request => request.Email)
            .Mailbox()
            .When(request => request.Email is not null);

        RuleFor(request => request.Invite)
            .Must(value => InputRules.Invite().IsMatch(value!))
            .When(request => request.Invite is not null)
            .WithMessage("must be a valid invitation code");
    }
}
