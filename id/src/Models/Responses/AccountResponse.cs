namespace Binguschat.Id.Models.Responses;

public sealed record AccountResponse(
    Guid Id,
    string Issuer,
    string Username,
    string DisplayName,
    long ProfileVersion);
