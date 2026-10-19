namespace Binguschat.Id.Models.Responses;

public sealed record ApiError(string Code, string Message, IReadOnlyList<ValidationIssue> Details);
