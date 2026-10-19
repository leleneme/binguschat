namespace Binguschat.Id.Database.Models;

public sealed class Invite
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public byte[] SecretHash { get; set; } = [];
    public int RemainingUses { get; set; } = 1;

    public DateTimeOffset CreatedAt { get; set; } = DateTimeOffset.UtcNow;
    public DateTimeOffset ExpiresAt { get; set; } = DateTimeOffset.UtcNow.AddDays(7);
    public DateTimeOffset? RevokedAt { get; set; }
}
