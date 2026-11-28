// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;
using Tomlyn;

namespace Binguschat.Guild.Configuration;

public static class ConfigLoader
{
    public static string? ResolvePath(string[] args) => args switch
    {
        ["--config", var path] => path,
        [] => File.Exists("config/local.toml") ? "config/local.toml" : "guild/config/local.toml",
        _ => null
    };

    public static AppConfig Load(string file)
    {
        var path = Path.GetFullPath(file);
        AppConfig config;

        try
        {
            config = TomlSerializer.Deserialize<AppConfig>(File.ReadAllText(path), new TomlSerializerOptions
            {
                PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower
            }) ?? throw new InvalidOperationException("Configuration is empty");
        }
        catch (Exception error) when (error is not IOException and not UnauthorizedAccessException)
        {
            throw new InvalidOperationException("Invalid TOML configuration; check field names and types");
        }

        var directory = Path.GetDirectoryName(path)!;
        config.Voice.ApiSecret = ReadSecret(config.Voice, directory);

        var validation = new ConfigValidator().Validate(config);
        if (!validation.IsValid)
        {
            var errors = validation.Errors.Select(error => $"{error.PropertyName}: {error.ErrorMessage}");
            throw new InvalidOperationException("Invalid configuration: " + string.Join("; ", errors));
        }

        config.Administration.Directory = Path.GetFullPath(config.Administration.Directory, directory);
        config.Attachments.Directory = Path.GetFullPath(config.Attachments.Directory, directory);
        return config;
    }

    // An unreadable or missing file yields an empty secret, which validation reports.
    private static string ReadSecret(VoiceOptions voice, string directory)
    {
        if (!voice.Enabled || string.IsNullOrWhiteSpace(voice.ApiSecretFile) || voice.ApiSecretFile.Contains('\0'))
        {
            return "";
        }

        try
        {
            return File.ReadAllText(Path.GetFullPath(voice.ApiSecretFile, directory)).Trim();
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            return "";
        }
    }
}
