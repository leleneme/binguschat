// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Globalization;
using System.Text.Json;
using Binguschat.Id.Services.Core;

namespace Binguschat.Id.Web;

public static class UiMessages
{
    private static readonly Dictionary<string, Dictionary<string, string>> Translations = Load();

    public static string[] SupportedLanguages => Translations.Keys.ToArray();

    public static string Format(string key, params object[] arguments) =>
        string.Format(CultureInfo.CurrentCulture, Get(key), arguments);

    public static string Get(string? key)
    {
        if (!string.IsNullOrEmpty(key))
        {
            for (var culture = CultureInfo.CurrentUICulture; culture.Name.Length > 0; culture = culture.Parent)
            {
                if (Translations.TryGetValue(culture.Name, out var messages) && messages.TryGetValue(key, out var message))
                {
                    return message;
                }
            }

            if (Translations["en"].TryGetValue(key, out var fallback))
            {
                return fallback;
            }
        }

        // Never display unknown validator messages, binding errors or exception text.
        return Get("form.invalid");
    }

    private static Dictionary<string, Dictionary<string, string>> Load()
    {
        var assembly = typeof(UiMessages).Assembly;
        var prefix = $"{assembly.GetName().Name}.resources.i18n.";
        var translations = new Dictionary<string, Dictionary<string, string>>(StringComparer.OrdinalIgnoreCase);

        foreach (var name in assembly.GetManifestResourceNames().Where(name => name.StartsWith(prefix) && name.EndsWith(".json")))
        {
            var language = name[prefix.Length..^5];
            translations.Add(language, JsonSerializer.Deserialize<Dictionary<string, string>>(
                Resources.Read($"resources/i18n/{language}.json"))
                ?? throw new InvalidOperationException($"Invalid UI message map: {language}"));
        }

        if (!translations.TryGetValue("en", out var english) || !english.ContainsKey("form.invalid"))
        {
            throw new InvalidOperationException("The English UI message map must define form.invalid");
        }

        return translations;
    }
}
