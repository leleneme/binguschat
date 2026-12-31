// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;

using System.Security.Cryptography;

namespace Binguschat.Guild.Services.Attachments;

public sealed class AttachmentTooLargeException() : Exception("Attachment exceeds the upload limit");

/// <summary>
/// Files are named by the hash of their content, so each is stored once however often it is uploaded;
/// uploads from before hashes are named by their ID. Names never come from anything the uploader sent.
/// Symbolic links inside the storage tree are refused.
/// </summary>
public sealed class AttachmentStorage
{
    private const UnixFileMode PrivateDirectory = UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute;

    private readonly string root;
    private readonly string incoming;
    private readonly SemaphoreSlim files = new(1, 1);

    public AttachmentStorage(AppConfig config)
    {
        root = Path.GetFullPath(config.Attachments.Directory);
        incoming = Path.Combine(root, ".incoming");
        CreatePrivateDirectory(root);
        CreatePrivateDirectory(incoming);
    }

    /// <summary>
    /// Held while a file and the rows that use it change together, so a file is never deleted while a new
    /// upload starts to share it.
    /// </summary>
    public async Task<IDisposable> LockAsync(CancellationToken cancellationToken)
    {
        await files.WaitAsync(cancellationToken);
        return new Lease(files);
    }

    /// <summary>
    /// Streams an upload into a temporary file and hashes it, stopping as soon as it exceeds
    /// <paramref name="maxBytes"/>.
    /// </summary>
    public async Task<(string Path, long Size, string Hash)> ReceiveAsync(Stream body, long maxBytes, CancellationToken cancellationToken)
    {
        var temporary = Path.Combine(incoming, $"{Guid.NewGuid():N}.tmp");
        long size = 0;
        using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);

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

                hash.AppendData(buffer, 0, count);
                await output.WriteAsync(buffer.AsMemory(0, count), cancellationToken);
            }

            await output.FlushAsync(cancellationToken);
            return (temporary, size, Convert.ToHexStringLower(hash.GetHashAndReset()));
        }
        catch
        {
            File.Delete(temporary);
            throw;
        }
    }

    /// <summary>
    /// Moves a received file to its permanent location (same filesystem, so atomic), or discards it when
    /// its content is already stored. Returns whether the file is new.
    /// </summary>
    public bool Publish(string temporary, string hash)
    {
        var destination = PathOf(hash);
        CreatePrivateDirectory(Path.GetDirectoryName(destination)!);
        EnsureNoLinks(destination);

        var stored = new FileInfo(destination);
        bool exists = stored.Exists;

        if (exists && stored.Length == new FileInfo(temporary).Length)
        {
            File.Delete(temporary);
            return false;
        }

        // A stored file of another size is damaged.
        File.Move(temporary, destination, overwrite: true);
        return !exists;
    }

    /// <summary>The name of an attachment's stored file.</summary>
    public static string NameOf(Guid id, string? hash) => hash ?? id.ToString("N");

    public Stream? Open(string name)
    {
        var path = PathOf(name);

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

    public void Delete(string name)
    {
        var path = PathOf(name);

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
    private string PathOf(string name) => Path.Combine(root, name[..2], name[2..4], name);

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

    private sealed class Lease(SemaphoreSlim files) : IDisposable
    {
        private int disposed;

        public void Dispose()
        {
            if (Interlocked.Exchange(ref disposed, 1) == 0)
            {
                files.Release();
            }
        }
    }
}
