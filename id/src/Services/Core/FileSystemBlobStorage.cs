// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Configuration;

namespace Binguschat.Id.Services.Core;

public sealed class FileSystemBlobStorage(AppConfig config) : IBlobStorage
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
        var temporary = Path.Combine(directory, $".{Guid.NewGuid():N}.tmp");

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

            return $"fs:{pool}:{id}";
        }
        finally
        {
            File.Delete(temporary);
        }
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
