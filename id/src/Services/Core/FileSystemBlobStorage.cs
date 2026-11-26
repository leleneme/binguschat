// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Configuration;

namespace Binguschat.Id.Services.Core;

public sealed class FileSystemBlobStorage(AppConfig config) : IBlobStorage, IBlobScanSource
{
    private readonly string root = Path.GetFullPath(config.BlobStorage.Fs.Root);

    public async Task<string> PutAsync(
        string pool,
        string id,
        Stream content,
        CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(content);
        cancellationToken.ThrowIfCancellationRequested();

        var destination = GetPath(pool, id);
        var directory = Path.GetDirectoryName(destination)!;

        Directory.CreateDirectory(directory);
        EnsureNoLinks(destination);

        // Publish from the same directory so readers never see a partially written blob.
        var fileName = Path.GetFileName(destination);
        var temporaryName = fileName.Length <= 200
            ? $".{fileName}.{Guid.NewGuid():N}.tmp"
            : $".{Guid.NewGuid():N}.tmp";
        var temporary = Path.Combine(directory, temporaryName);

        try
        {
            await using (var output = new FileStream(temporary, new FileStreamOptions
            {
                Mode = FileMode.CreateNew,
                Access = FileAccess.Write,
                Share = FileShare.None,
                Options = FileOptions.Asynchronous | FileOptions.SequentialScan
            }))
            {
                await content.CopyToAsync(output, cancellationToken);
                await output.FlushAsync(cancellationToken);
            }

            cancellationToken.ThrowIfCancellationRequested();
            File.Move(temporary, destination, overwrite: true);

            return GetReference(pool, id);
        }
        finally
        {
            File.Delete(temporary);
        }
    }

    public IBlobScanSource? ScanSource => this;

    public string GetReference(string pool, string id) => $"fs:{pool}:{id}";

    public bool TryParseReference(string reference, out string pool, out string id)
    {
        var parts = reference.Split(':', 3);

        if (parts is ["fs", var parsedPool, var parsedId])
        {
            pool = parsedPool;
            id = parsedId;
            return true;
        }

        pool = id = "";
        return false;
    }

    /// <summary>Enumerates one avatar shard without following symbolic links.</summary>
    public IEnumerator<string> EnumerateAvatarShard(int shard)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(shard);
        ArgumentOutOfRangeException.ThrowIfGreaterThan(shard, 65535);

        var prefix = shard.ToString("x4");
        var path = GetPath("avatars", $"{prefix[..2]}/{prefix[2..]}/_scan");
        var directory = Path.GetDirectoryName(path)!;

        try
        {
            return Directory.EnumerateFiles(directory, "*", new EnumerationOptions
            {
                AttributesToSkip = FileAttributes.ReparsePoint,
                IgnoreInaccessible = false
            }).GetEnumerator();
        }
        catch (DirectoryNotFoundException)
        {
            return Enumerable.Empty<string>().GetEnumerator();
        }
    }

    public AvatarBlobFile? DescribeAvatarFile(int shard, string path)
    {
        var name = Path.GetFileName(path);

        bool temporary = name.Length == 107 && name[0] == '.' && name[70] == '.' &&
            name.EndsWith(".tmp", StringComparison.Ordinal) && IsHex(name.AsSpan(71, 32));
        var target = temporary ? name.Substring(1, 69) : name;
        if (target.Length != 69 || !target.EndsWith(".webp", StringComparison.Ordinal) || !IsHex(target.AsSpan(0, 64)))
        {
            return null;
        }

        var prefix = shard.ToString("x4");
        if (!target.StartsWith(prefix, StringComparison.Ordinal))
        {
            return null;
        }

        var parent = $"{prefix[..2]}/{prefix[2..]}/";
        return new AvatarBlobFile(parent + name, parent + target, temporary);
    }

    public DateTimeOffset? GetLastWriteTime(string pool, string id)
    {
        var path = GetPhysicalPath(pool, id);
        if (path is null)
        {
            return null;
        }

        return new DateTimeOffset(File.GetLastWriteTimeUtc(path));
    }

    private static bool IsHex(ReadOnlySpan<char> value)
    {
        foreach (var character in value)
        {
            if (character is not (>= '0' and <= '9' or >= 'a' and <= 'f'))
            {
                return false;
            }
        }

        return true;
    }

    public Task DeleteAsync(string pool, string id, CancellationToken cancellationToken = default)
    {
        cancellationToken.ThrowIfCancellationRequested();

        var path = GetPath(pool, id);

        try
        {
            File.Delete(path);
        }
        catch (DirectoryNotFoundException)
        {
            // Missing blobs are already deleted.
        }

        return Task.CompletedTask;
    }

    public Task<Stream?> ReadAsync(string pool, string id, CancellationToken cancellationToken = default)
    {
        cancellationToken.ThrowIfCancellationRequested();

        var path = GetPath(pool, id);

        try
        {
            Stream stream = new FileStream(path, new FileStreamOptions
            {
                Mode = FileMode.Open,
                Access = FileAccess.Read,
                Share = FileShare.Read | FileShare.Delete,
                Options = FileOptions.Asynchronous | FileOptions.SequentialScan
            });

            return Task.FromResult<Stream?>(stream);
        }
        catch (FileNotFoundException)
        {
            return Task.FromResult<Stream?>(null);
        }
        catch (DirectoryNotFoundException)
        {
            return Task.FromResult<Stream?>(null);
        }
    }

    /// <summary>Returns the absolute path to an existing blob, or null when it does not exist.</summary>
    public string? GetPhysicalPath(string pool, string id)
    {
        var path = GetPath(pool, id);

        try
        {
            var attributes = File.GetAttributes(path);
            return (attributes & FileAttributes.Directory) == 0 ? path : null;
        }
        catch (FileNotFoundException)
        {
            return null;
        }
        catch (DirectoryNotFoundException)
        {
            return null;
        }
    }

    private string GetPath(string pool, string id)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(pool);
        ArgumentException.ThrowIfNullOrWhiteSpace(id);

        if (pool.Length > 64 || !pool.All(character => char.IsAsciiLetterOrDigit(character) || character is '_' or '-'))
        {
            throw new ArgumentException("Pool must contain 1–64 ASCII letters, digits, underscores or hyphens", nameof(pool));
        }

        var segments = id.Split('/');

        if (id.Length > 1024 || segments.Any(segment =>
            segment.Length is 0 or > 255 ||
            segment is "." or ".." ||
            segment.EndsWith('.') ||
            !segment.All(character => char.IsAsciiLetterOrDigit(character) || character is '_' or '-' or '.')))
        {
            throw new ArgumentException("ID must be a relative path of safe filename segments separated by /", nameof(id));
        }

        var path = Path.Combine(root, pool, Path.Combine(segments));
        EnsureNoLinks(path);

        return path;
    }

    private void EnsureNoLinks(string path)
    {
        var current = root;

        foreach (var segment in Path.GetRelativePath(root, path).Split(Path.DirectorySeparatorChar))
        {
            current = Path.Combine(current, segment);

            try
            {
                if ((File.GetAttributes(current) & FileAttributes.ReparsePoint) != 0)
                {
                    throw new IOException("Symbolic links inside blob storage are not supported");
                }
            }
            catch (FileNotFoundException)
            {
                return;
            }
            catch (DirectoryNotFoundException)
            {
                return;
            }
        }
    }
}
