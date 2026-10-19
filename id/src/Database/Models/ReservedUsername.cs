namespace Binguschat.Id.Database.Models;

public sealed class ReservedUsername
{
    public string Username { get; set; } = "";
    public DateTimeOffset ReservedAt { get; set; } = DateTimeOffset.UtcNow;
}
