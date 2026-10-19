namespace Binguschat.Id.Models.Responses;

public sealed record ValidationIssue(string Field, string Code, string Message);
