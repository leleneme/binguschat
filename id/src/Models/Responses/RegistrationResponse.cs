namespace Binguschat.Id.Models.Responses;

/// <summary>The new account and recovery information.</summary>
/// <param name="Account">Public account details.</param>
/// <param name="RecoveryCode">Secret recovery credential, returned only once.</param>
/// <param name="EmailVerificationRequired">Always true for a newly registered account.</param>
/// <param name="VerificationEmailSent">Whether SMTP accepted the initial verification email.</param>
public sealed record RegistrationResponse(
    AccountResponse Account,
    string RecoveryCode,
    bool EmailVerificationRequired,
    bool VerificationEmailSent)
{
    public override string ToString() => "RegistrationResponse[credentials redacted]";
}
