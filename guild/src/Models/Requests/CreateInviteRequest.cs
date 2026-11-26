// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Services.Domain;
using FluentValidation;

namespace Binguschat.Guild.Models.Requests;

public sealed record CreateInviteRequest(int? MaxUses, int? ExpiresInSeconds);

public sealed class CreateInviteRequestValidator : AbstractValidator<CreateInviteRequest>
{
    public CreateInviteRequestValidator()
    {
        RuleFor(request => request.MaxUses).InclusiveBetween(1, 1000);

        // Five minutes to thirty days.
        RuleFor(request => request.ExpiresInSeconds).InclusiveBetween(300, InviteService.MaxLifetimeDays * 24 * 3600);
    }
}
