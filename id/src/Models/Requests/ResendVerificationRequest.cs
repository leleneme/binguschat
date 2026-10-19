using Binguschat.Id.Models;
using FluentValidation;

namespace Binguschat.Id.Models.Requests;

/// <summary>Requests another code without disclosing whether the address has an account.</summary>
/// <param name="Email">The address to which a verification code may be sent.</param>
public sealed record ResendVerificationRequest(string? Email)
{
    public override string ToString() => "ResendVerificationRequest[address redacted]";
}

public sealed class ResendVerificationValidator : AbstractValidator<ResendVerificationRequest>
{
    public ResendVerificationValidator()
    {
        RuleFor(request => request.Email)
            .Mailbox();
    }
}
