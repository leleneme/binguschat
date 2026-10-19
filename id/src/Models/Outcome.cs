namespace Binguschat.Id.Models;

public sealed record Outcome<T>(T? Value, ServiceError? Error)
{
    public static Outcome<T> Success(T value) => new(value, null);

    public static Outcome<T> Fail(ServiceError error) => new(default, error);

    public override string ToString() => Error is null ? "Outcome[success]" : $"Outcome[{Error}]";
}
