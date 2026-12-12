// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using FluentValidation;

namespace Binguschat.Guild.Models.Requests;

public sealed record UpdateGuildRequest(string? Name, string? MembershipMode);

public sealed record CreateRoleRequest(string? Name, int? Color, PermissionPatch? Permissions);

public sealed record UpdateRoleRequest(string? Name, int? Color, int? Position, PermissionPatch? Permissions);

public sealed record SetMemberRolesRequest(IReadOnlyList<Guid>? RoleIds);

public sealed record RenameEmojiRequest(string? Name);

public sealed record BanRequest(string? Reason);

public sealed class UpdateGuildRequestValidator : AbstractValidator<UpdateGuildRequest>
{
    public UpdateGuildRequestValidator()
    {
        RuleFor(request => request.Name).Must(name => Names.Valid(name, 100)).When(request => request.Name is not null)
            .WithMessage("must contain 1 to 100 Unicode characters without control characters");
        RuleFor(request => request.MembershipMode).Must(mode => mode is MembershipModes.Open or MembershipModes.InviteOnly or MembershipModes.Closed)
            .When(request => request.MembershipMode is not null).WithMessage("must be open, invite_only or closed");
    }
}

public sealed class CreateRoleRequestValidator : AbstractValidator<CreateRoleRequest>
{
    public CreateRoleRequestValidator()
    {
        RuleFor(request => request.Name).Must(name => Names.Valid(name, 100))
            .WithMessage("must contain 1 to 100 Unicode characters without control characters");
        RuleFor(request => request.Color).InclusiveBetween(0, 0xFFFFFF);
    }
}

public sealed class UpdateRoleRequestValidator : AbstractValidator<UpdateRoleRequest>
{
    public UpdateRoleRequestValidator()
    {
        RuleFor(request => request.Name).Must(name => Names.Valid(name, 100)).When(request => request.Name is not null)
            .WithMessage("must contain 1 to 100 Unicode characters without control characters");
        RuleFor(request => request.Color).InclusiveBetween(0, 0xFFFFFF);
        RuleFor(request => request.Position).GreaterThanOrEqualTo(1);
    }
}

public sealed class SetMemberRolesRequestValidator : AbstractValidator<SetMemberRolesRequest>
{
    public SetMemberRolesRequestValidator()
    {
        RuleFor(request => request.RoleIds).NotNull()
            .Must(ids => ids is not null && ids.Count <= 250 && ids.Distinct().Count() == ids.Count)
            .WithMessage("must list at most 250 distinct role IDs");
    }
}

public sealed class BanRequestValidator : AbstractValidator<BanRequest>
{
    public BanRequestValidator()
    {
        RuleFor(request => request.Reason).Must(reason => reason is null || (InputRules.ValidUnicode(reason) && InputRules.Length(reason) <= 1000))
            .WithMessage("must contain at most 1000 Unicode characters");
    }
}

internal static class Names
{
    public static bool Valid(string? value, int max) =>
        value is not null && InputRules.ValidUnicode(value) && value.Trim().Length == value.Length &&
        InputRules.Length(value) is >= 1 and var length && length <= max && !value.Any(char.IsControl);
}
