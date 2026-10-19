namespace Binguschat.Id.Models.Responses;

/// <summary>A newly created ID session.</summary>
/// <param name="SessionId">Public session identifier.</param>
/// <param name="Token">Secret bearer credential, returned only once.</param>
/// <param name="ExpiresAt">The initial inactivity deadline in UTC.</param>
public sealed record LoginResponse(Guid SessionId, string Token, DateTimeOffset ExpiresAt)
{
    public override string ToString() => "LoginResponse[credentials redacted]";
}
