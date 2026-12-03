// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Services.Presence;
using FluentValidation;

namespace Binguschat.Guild.Models.Requests;

public sealed record PresenceRequest(string? Status);

public sealed class PresenceRequestValidator : AbstractValidator<PresenceRequest>
{
    public PresenceRequestValidator()
    {
        RuleFor(request => request.Status).NotNull().Must(status => status is not null && PresenceStatuses.Reported.Contains(status));
    }
}
