// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;

namespace Binguschat.Guild.Services.Attachments;

public sealed class AttachmentTooLargeException() : Exception("Attachment exceeds the upload limit");

/// <summary>
/// Stores attachment files on the local filesystem. File paths derive only from the attachment's random
/// ID, never from anything the uploader sent. Directories are owner-only on Unix, and symbolic links
/// inside the storage tree are refused. Adapted from the ID service's FileSystemBlobStorage; the two
/// projects keep separate copies for now.
/// </summary>
public sealed class AttachmentStorage
{
    private const UnixFileMode PrivateDirectory = UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute;

    private readonly string root;
    private readonly string incoming;

    public AttachmentStorage(AppConfig config)
    {
        root = Path.GetFullPath(config.Attachments.Directory);
        incoming = Path.Combine(root, ".incoming");
        CreatePrivateDirectory(root);
        CreatePrivateDirectory(incoming);
    }

    /// <summary>Streams an upload into a temporary file, stopping as soon as it exceeds <paramref name="maxBytes"/>.</summary>
    public async Task<(string Path, long Size)> ReceiveAsync(Stream body, long maxBytes, CancellationToken cancellationToken)
    {
        var temporary = Path.Combine(incoming, $"{Guid.NewGuid():N}.tmp");
        long size = 0;

        try
        {
            var options = new FileStreamOptions
            {
                Mode = FileMode.CreateNew,
                Access = FileAccess.Write,
                Share = FileShare.None,
                Options = FileOptions.Asynchronous | FileOptions.SequentialScan
            };

            if (!OperatingSystem.IsWindows())
            {
                options.UnixCreateMode = UnixFileMode.UserRead | UnixFileMode.UserWrite;
            }

            await using var output = new FileStream(temporary, options);

            var buffer = new byte[81920];
            int count;

            while ((count = await body.ReadAsync(buffer, cancellationToken)) > 0)
            {
                size += count;

                if (size > maxBytes)
                {
                    throw new AttachmentTooLargeException();
                }

                await output.WriteAsync(buffer.AsMemory(0, count), cancellationToken);
            }

            await output.FlushAsync(cancellationToken);
            return (temporary, size);
        }
        catch
        {
            File.Delete(temporary);
            throw;
        }
    }

    /// <summary>Moves a received file to its permanent, ID-derived location (same filesystem, so atomic).</summary>
    public void Publish(string temporary, Guid id)
    {
        var destination = PathOf(id);
        CreatePrivateDirectory(Path.GetDirectoryName(destination)!);
        EnsureNoLinks(destination);
        File.Move(temporary, destination, overwrite: false);
    }

    public Stream? Open(Guid id)
    {
        var path = PathOf(id);

        try
        {
            EnsureNoLinks(path);

            // Sharing delete access lets cleanup remove a file while a download is still streaming it.
            return new FileStream(path, new FileStreamOptions
            {
                Mode = FileMode.Open,
                Access = FileAccess.Read,
                Share = FileShare.Read | FileShare.Delete,
                Options = FileOptions.Asynchronous | FileOptions.SequentialScan
            });
        }
        catch (Exception error) when (error is FileNotFoundException or DirectoryNotFoundException)
        {
            return null;
        }
    }

    public void Delete(Guid id)
    {
        var path = PathOf(id);

        try
        {
            EnsureNoLinks(path);
            File.Delete(path);
        }
        catch (DirectoryNotFoundException)
        {
            // Missing files are already deleted.
        }
    }

    public void Discard(string temporary) => File.Delete(temporary);

    /// <summary>Removes temporary files abandoned by interrupted uploads.</summary>
    public void DiscardStaleIncoming(TimeSpan age)
    {
        foreach (var file in Directory.EnumerateFiles(incoming, "*.tmp",
            new EnumerationOptions { AttributesToSkip = FileAttributes.ReparsePoint }))
        {
            if (DateTime.UtcNow - File.GetLastWriteTimeUtc(file) > age)
            {
                File.Delete(file);
            }
        }
    }

    // Two levels of fan-out keep directories small: ab/cd/abcd....
    private string PathOf(Guid id)
    {
        var name = id.ToString("N");
        return Path.Combine(root, name[..2], name[2..4], name);
    }

    // Refuses any symbolic link (or other reparse point) between the storage root and the path.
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
                    throw new IOException("Symbolic links inside attachment storage are not supported");
                }
            }
            catch (Exception error) when (error is FileNotFoundException or DirectoryNotFoundException)
            {
                return;
            }
        }
    }

    private static void CreatePrivateDirectory(string path)
    {
        if (OperatingSystem.IsWindows())
        {
            Directory.CreateDirectory(path);
        }
        else
        {
            Directory.CreateDirectory(path, PrivateDirectory);
        }
    }
}
