// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Services.Core;
using FluentValidation;

namespace Binguschat.Guild.Models.Requests;

/// <summary>An admission proof, plus an invite when joining an invite-only guild.</summary>
public sealed record CreateSessionRequest(string? Proof, string? Invite)
{
    public override string ToString() => "CreateSessionRequest[credentials redacted]";
}

public sealed class CreateSessionRequestValidator : AbstractValidator<CreateSessionRequest>
{
    public CreateSessionRequestValidator()
    {
        RuleFor(request => request.Proof).NotEmpty().MaximumLength(AdmissionProofVerifier.MaxProofLength);
        RuleFor(request => request.Invite).Must(InputRules.IsSecret).When(request => request.Invite is not null)
            .WithMessage("must be an invite code");
    }
}
