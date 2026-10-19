namespace Binguschat.Id.Database.Models;

public sealed class EmailVerification
{
    public Guid UserId { get; set; }
    public Guid Id { get; set; } = Guid.NewGuid();
    public string Email { get; set; } = "";
    public string CodeHash { get; set; } = "";
    public int FailedAttempts { get; set; }

    public DateTimeOffset CreatedAt { get; set; }
    public DateTimeOffset ExpiresAt { get; set; }
    public DateTimeOffset NextSendAt { get; set; }

    public DateTimeOffset SendWindowStartedAt { get; set; }
    public int SendCount { get; set; } = 1;
}
