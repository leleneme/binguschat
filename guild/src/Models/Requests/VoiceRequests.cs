// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using FluentValidation;

namespace Binguschat.Guild.Models.Requests;

public sealed record VoiceSelfRequest(bool? SelfMute, bool? SelfDeaf);

public sealed class VoiceSelfRequestValidator : AbstractValidator<VoiceSelfRequest>
{
    public VoiceSelfRequestValidator()
    {
        RuleFor(request => request.SelfMute).NotNull();
        RuleFor(request => request.SelfDeaf).NotNull();
    }
}

public sealed record VoiceMemberRequest(bool? ServerMute);

public sealed class VoiceMemberRequestValidator : AbstractValidator<VoiceMemberRequest>
{
    public VoiceMemberRequestValidator()
    {
        RuleFor(request => request.ServerMute).NotNull();
    }
}
