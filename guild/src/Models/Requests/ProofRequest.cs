// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Services.Core;
using FluentValidation;

namespace Binguschat.Guild.Models.Requests;

/// <summary>An admission proof, for creating or revalidating a guild session.</summary>
public sealed record ProofRequest(string? Proof)
{
    public override string ToString() => "ProofRequest[credentials redacted]";
}

public sealed class ProofRequestValidator : AbstractValidator<ProofRequest>
{
    public ProofRequestValidator()
    {
        RuleFor(request => request.Proof).NotEmpty().MaximumLength(AdmissionProofVerifier.MaxProofLength);
    }
}
