// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;

namespace Binguschat.Guild.Services.Core;

/// <summary>
/// Icon files live beside attachments and are named only by the SHA-256 of their content, so a changed
/// icon is a new file and an unchanged one is never rewritten.
/// </summary>
public sealed class GuildIconStorage
{
    private const UnixFileMode PrivateDirectory = UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute;

    private readonly string root;

    public GuildIconStorage(AppConfig config)
    {
        root = Path.Combine(Path.GetFullPath(config.Attachments.Directory), ".icons");

        if (OperatingSystem.IsWindows())
        {
            Directory.CreateDirectory(root);
        }
        else
        {
            Directory.CreateDirectory(root, PrivateDirectory);
        }
    }

    public static bool IsHash(string value) =>
        value.Length == 64 && value.All(character => character is >= '0' and <= '9' or >= 'a' and <= 'f');

    public async Task WriteAsync(string hash, byte[] content, CancellationToken cancellationToken)
    {
        var path = PathOf(hash);

        if (File.Exists(path))
        {
            return;
        }

        var temporary = Path.Combine(root, $"{Guid.NewGuid():N}.tmp");

        try
        {
            await File.WriteAllBytesAsync(temporary, content, cancellationToken);
            File.Move(temporary, path, overwrite: true);
        }
        catch
        {
            File.Delete(temporary);
            throw;
        }
    }

    public Stream? Open(string hash)
    {
        try
        {
            return new FileStream(PathOf(hash), new FileStreamOptions
            {
                Mode = FileMode.Open,
                Access = FileAccess.Read,
                Share = FileShare.Read | FileShare.Delete,
                Options = FileOptions.Asynchronous | FileOptions.SequentialScan
            });
        }
        catch (FileNotFoundException)
        {
            return null;
        }
    }

    public void Delete(string hash) => File.Delete(PathOf(hash));

    private string PathOf(string hash) => Path.Combine(root, $"{hash}.webp");
}
