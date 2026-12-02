// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Models.Responses;

/// <summary>The new account and recovery information.</summary>
/// <param name="Account">Public account details.</param>
/// <param name="RecoveryCode">Secret recovery credential, returned only once.</param>
/// <param name="EmailVerificationRequired">Whether the account has an email to verify before guild admission.</param>
/// <param name="VerificationEmailSent">Whether SMTP accepted the initial verification email.</param>
public sealed record RegistrationResponse(
    AccountResponse Account,
    string RecoveryCode,
    bool EmailVerificationRequired,
    bool VerificationEmailSent)
{
    public override string ToString() => "RegistrationResponse[credentials redacted]";
}
