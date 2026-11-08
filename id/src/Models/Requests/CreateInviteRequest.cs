// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using FluentValidation;

namespace Binguschat.Id.Models.Requests;

public sealed record CreateInviteRequest(int Uses = 1, int ExpiresInDays = 7);

public sealed class CreateInviteValidator : AbstractValidator<CreateInviteRequest>
{
    public CreateInviteValidator()
    {
        RuleFor(request => request.Uses).InclusiveBetween(1, 10000);
        RuleFor(request => request.ExpiresInDays).InclusiveBetween(1, 365);
    }
}
