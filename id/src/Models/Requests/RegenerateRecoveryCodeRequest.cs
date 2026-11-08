// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models;
using FluentValidation;

namespace Binguschat.Id.Models.Requests;

public sealed record RegenerateRecoveryCodeRequest(string? Password)
{
    public override string ToString() => "RegenerateRecoveryCodeRequest[credentials redacted]";
}

public sealed class RegenerateRecoveryCodeRequestValidator : AbstractValidator<RegenerateRecoveryCodeRequest>
{
    public RegenerateRecoveryCodeRequestValidator()
    {
        RuleFor(request => request.Password)
            .Cascade(CascadeMode.Stop)
            .NotNull()
            .Must(value => InputRules.ValidUnicode(value!) && InputRules.Length(value!) <= 1024)
            .WithMessage("must contain valid Unicode and at most 1024 code points");
    }
}
