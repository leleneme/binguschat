// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;
using Tomlyn;

namespace Binguschat.Id.Configuration;

public static class ConfigLoader
{
    public static AppConfig Load(string file)
    {
        var path = Path.GetFullPath(file);
        AppConfig config;

        try
        {
            var options = new TomlSerializerOptions
            {
                PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower
            };

            config = TomlSerializer.Deserialize<AppConfig>(File.ReadAllText(path), options)
                ?? throw new InvalidOperationException("Configuration is empty");
        }
        catch (Exception error) when (error is not IOException and not UnauthorizedAccessException)
        {
            throw new InvalidOperationException("Invalid TOML configuration; check field names and types");
        }

        var validation = new ConfigValidator().Validate(config);

        if (!validation.IsValid)
        {
            var errors = validation.Errors.Select(error => $"{error.PropertyName}: {error.ErrorMessage}");
            throw new InvalidOperationException("Invalid configuration: " + string.Join("; ", errors));
        }

        var directory = Path.GetDirectoryName(path)!;
        config.Signing.PrivateKey = Path.GetFullPath(config.Signing.PrivateKey, directory);
        config.Signing.PublicKeys = config.Signing.PublicKeys.Select(key => Path.GetFullPath(key, directory)).ToList();
        config.Web.KeyDirectory = Path.GetFullPath(config.Web.KeyDirectory, directory);
        config.Administration.Directory = Path.GetFullPath(config.Administration.Directory, directory);
        config.BlobStorage.Fs.Root = Path.GetFullPath(config.BlobStorage.Fs.Root, directory);

        return config;
    }
}
