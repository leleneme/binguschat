// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using FluentValidation;

namespace Binguschat.Guild.Models.Requests;

/// <summary>Revokes one member's sessions, or every session when <c>All</c> is set.</summary>
public sealed record RevokeSessionsRequest(Guid? MemberId, bool All);

public sealed class RevokeSessionsRequestValidator : AbstractValidator<RevokeSessionsRequest>
{
    public RevokeSessionsRequestValidator()
    {
        RuleFor(request => request).Must(request => request.All != (request.MemberId is { } id && id != Guid.Empty))
            .WithMessage("must name exactly one of member_id or all");
    }
}

public sealed record SetMembershipRequest(string? Mode);

public sealed class SetMembershipRequestValidator : AbstractValidator<SetMembershipRequest>
{
    public SetMembershipRequestValidator()
    {
        RuleFor(request => request.Mode).Must(mode => mode is MembershipModes.Open or MembershipModes.InviteOnly or MembershipModes.Closed)
            .WithMessage("must be open, invite_only or closed");
    }
}
