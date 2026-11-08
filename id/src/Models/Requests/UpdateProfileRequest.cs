// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models;
using FluentValidation;

namespace Binguschat.Id.Models.Requests;

/// <summary>Null or omitted fields remain unchanged; an empty bio clears it.</summary>
public sealed record UpdateProfileRequest(string? DisplayName, string? Bio);

public sealed class UpdateProfileValidator : AbstractValidator<UpdateProfileRequest>
{
    public UpdateProfileValidator()
    {
        RuleFor(request => request.DisplayName)
            .Must(value => !string.IsNullOrWhiteSpace(value) && InputRules.ValidUnicode(value) && InputRules.Length(value) <= 64)
            .When(request => request.DisplayName is not null)
            .WithMessage("must contain non-whitespace text and at most 64 Unicode code points");

        RuleFor(request => request.Bio)
            .Must(value => InputRules.ValidUnicode(value!) && InputRules.Length(value!) <= 300)
            .When(request => request.Bio is not null)
            .WithMessage("must contain valid Unicode and at most 300 code points");
    }
}
