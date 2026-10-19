using System.Security.Cryptography;
using System.Text;

namespace Binguschat.Id.Services.Core;

public static class Secrets
{
    public static string Generate()
    {
        var bytes = RandomNumberGenerator.GetBytes(32);

        return Convert.ToBase64String(bytes)
            .TrimEnd('=')
            .Replace('+', '-')
            .Replace('/', '_');
    }

    public static byte[] Hash(string value) => SHA256.HashData(Encoding.UTF8.GetBytes(value));

    public static bool Matches(string value, byte[] hash) =>
        CryptographicOperations.FixedTimeEquals(Hash(value), hash);
}
