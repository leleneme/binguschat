// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using FluentValidation;

namespace Binguschat.Guild.Models.Requests;

/// <summary>The type is <c>text</c> or <c>voice</c>, text when omitted, and never changes.</summary>
public sealed record CreateChannelRequest(string? Name, string? Topic, int? SlowmodeSeconds, string? Type = null);

/// <summary>Omitted fields keep their value; an empty topic clears it.</summary>
public sealed record UpdateChannelRequest(string? Name, string? Topic, int? Position, int? SlowmodeSeconds);

/// <summary>A role's complete override in one channel: null (or omitted) inherits the role's guild-wide value.</summary>
public sealed record ChannelOverrideRequest(
    bool? ViewChannel,
    bool? ReadHistory,
    bool? SendMessages,
    bool? ManageMessages,
    bool? Connect = null,
    bool? Speak = null,
    bool? Video = null,
    bool? Stream = null);

public sealed class CreateChannelRequestValidator : AbstractValidator<CreateChannelRequest>
{
    public CreateChannelRequestValidator()
    {
        RuleFor(request => request.Name).Must(name => Names.Valid(name, 100))
            .WithMessage("must contain 1 to 100 Unicode characters without control characters");
        RuleFor(request => request.Topic).Must(ChannelRules.ValidTopic).WithMessage("must contain at most 1000 Unicode characters");
        RuleFor(request => request.SlowmodeSeconds).InclusiveBetween(0, ChannelRules.MaxSlowmodeSeconds);
        RuleFor(request => request.Type).Must(type => type is null || ChannelTypes.IsKnown(type)).WithMessage("must be text or voice");
    }
}

public sealed class UpdateChannelRequestValidator : AbstractValidator<UpdateChannelRequest>
{
    public UpdateChannelRequestValidator()
    {
        RuleFor(request => request.Name).Must(name => Names.Valid(name, 100)).When(request => request.Name is not null)
            .WithMessage("must contain 1 to 100 Unicode characters without control characters");
        RuleFor(request => request.Topic).Must(ChannelRules.ValidTopic).WithMessage("must contain at most 1000 Unicode characters");
        RuleFor(request => request.Position).GreaterThanOrEqualTo(0);
        RuleFor(request => request.SlowmodeSeconds).InclusiveBetween(0, ChannelRules.MaxSlowmodeSeconds);
    }
}

public static class ChannelRules
{
    // Six hours, the longest useful pause between messages.
    public const int MaxSlowmodeSeconds = 21600;

    public static bool ValidTopic(string? topic) =>
        topic is null || (InputRules.ValidUnicode(topic) && InputRules.Length(topic) <= 1000);
}
