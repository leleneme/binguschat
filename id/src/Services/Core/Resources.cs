using System.Reflection;

namespace Binguschat.Id.Services.Core;

public static class Resources
{
    public static string Read(string path)
    {
        var assembly = Assembly.GetExecutingAssembly();
        var resourceName = $"{assembly.GetName().Name}.{path.Replace('/', '.')}";

        using var stream = assembly.GetManifestResourceStream(resourceName)
            ?? throw new InvalidOperationException($"Missing resource: {path}");

        using var reader = new StreamReader(stream);
        return reader.ReadToEnd();
    }
}
