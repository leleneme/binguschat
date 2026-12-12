// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using NetVips;

namespace Binguschat.Guild.Services.Core;

public sealed record ProcessedEmoji(byte[] Content, bool Animated);

/// <summary>Normalizes an uploaded emoji to a WebP of at most 128x128 without metadata, keeping animation.</summary>
public sealed class GuildEmojiProcessor : IDisposable
{
    public const int MaxUploadBytes = 256 * 1024;
    public const int MaxSize = 128;

    public static readonly ApiFailure Busy = new(503, "service_busy", "The server is busy, try again shortly", RetryAfter: 5);
    public static readonly ApiFailure InvalidImage = new(400, "invalid_image", "Image is malformed or unsupported");
    public static readonly ApiFailure UnsupportedImage = new(415, "unsupported_media_type", "Content-Type must match PNG, JPEG, WebP or GIF image data");
    public static readonly ApiFailure TooManyPixels = new(422, "image_too_large", "Image must contain at most 16 megapixels in total, and the result at most 256 KiB");
    public static readonly ApiFailure TooLarge = new(413, "request_too_large", "Emoji exceeds the 256 KiB upload limit");

    private const long MaxPixels = 16_000_000;
    private const int BufferSlots = 4;
    private const int ProcessingSlots = 1;
    private static readonly TimeSpan QueueTimeout = TimeSpan.FromSeconds(4);

    // Uploads are buffered before taking a processing slot so slow clients cannot hold one.
    private readonly SemaphoreSlim bufferSlots = new(BufferSlots);
    private readonly SemaphoreSlim processingSlots = new(ProcessingSlots);

    public async Task<Outcome<ProcessedEmoji>> ProcessAsync(Stream input, string contentType, CancellationToken cancellationToken)
    {
        if (!await bufferSlots.WaitAsync(QueueTimeout, cancellationToken))
        {
            return Outcome<ProcessedEmoji>.Fail(Busy);
        }

        try
        {
            using var buffer = new MemoryStream();
            var chunk = new byte[16384];
            int count;

            while ((count = await input.ReadAsync(chunk, cancellationToken)) > 0)
            {
                if (buffer.Length + count > MaxUploadBytes)
                {
                    return Outcome<ProcessedEmoji>.Fail(TooLarge);
                }

                buffer.Write(chunk, 0, count);
            }

            if (!await processingSlots.WaitAsync(QueueTimeout, cancellationToken))
            {
                return Outcome<ProcessedEmoji>.Fail(Busy);
            }

            try
            {
                var encoded = buffer.ToArray();
                return await Task.Run(() => Transform(encoded, contentType, cancellationToken), cancellationToken);
            }
            finally
            {
                processingSlots.Release();
            }
        }
        finally
        {
            bufferSlots.Release();
        }
    }

    private static Outcome<ProcessedEmoji> Transform(byte[] encoded, string contentType, CancellationToken cancellationToken)
    {
        var format = DetectFormat(encoded);

        if (format is null)
        {
            return Outcome<ProcessedEmoji>.Fail(InvalidImage);
        }

        if (!string.Equals(format, contentType, StringComparison.OrdinalIgnoreCase))
        {
            return Outcome<ProcessedEmoji>.Fail(UnsupportedImage);
        }

        try
        {
            // Explicit loaders prevent other formats (such as SVG) from invoking a different decoder.
            using var header = format switch
            {
                "image/png" => Image.PngloadBuffer(encoded, access: Enums.Access.Sequential, failOn: Enums.FailOn.Warning),
                "image/jpeg" => Image.JpegloadBuffer(encoded, access: Enums.Access.Sequential, failOn: Enums.FailOn.Warning),
                "image/gif" => Image.GifloadBuffer(encoded, access: Enums.Access.Sequential, failOn: Enums.FailOn.Warning),
                _ => Image.WebploadBuffer(encoded, access: Enums.Access.Sequential, failOn: Enums.FailOn.Warning)
            };

            long frames = header.GetTypeOf("n-pages") != 0 ? Math.Max(1, (int)header.Get("n-pages")) : 1;

            if ((long)header.Width * header.Height * frames > MaxPixels)
            {
                return Outcome<ProcessedEmoji>.Fail(TooManyPixels);
            }

            bool animated = frames > 1 && format is "image/gif" or "image/webp";
            using var resized = Image.ThumbnailBuffer(encoded, MaxSize, height: MaxSize, size: Enums.Size.Down,
                optionString: animated ? "n=-1" : null, failOn: Enums.FailOn.Warning);

            using var pixels = resized.Cast(Enums.BandFormat.Uchar, shift: true);

            var output = animated
                ? pixels.WebpsaveBuffer(q: 80, effort: 4, keep: Enums.ForeignKeep.None)
                : pixels.WebpsaveBuffer(lossless: true, effort: 4, keep: Enums.ForeignKeep.None);

            cancellationToken.ThrowIfCancellationRequested();

            return output.Length > MaxUploadBytes
                ? Outcome<ProcessedEmoji>.Fail(TooManyPixels)
                : Outcome<ProcessedEmoji>.Success(new ProcessedEmoji(output, animated));
        }
        catch (VipsException) when (cancellationToken.IsCancellationRequested)
        {
            throw new OperationCanceledException(cancellationToken);
        }
        catch (VipsException)
        {
            return Outcome<ProcessedEmoji>.Fail(InvalidImage);
        }
    }

    private static string? DetectFormat(ReadOnlySpan<byte> encoded)
    {
        if (encoded.StartsWith(new byte[] { 137, 80, 78, 71, 13, 10, 26, 10 }))
        {
            return "image/png";
        }

        if (encoded.StartsWith(new byte[] { 0xff, 0xd8, 0xff }))
        {
            return "image/jpeg";
        }

        if (encoded.StartsWith("GIF87a"u8) || encoded.StartsWith("GIF89a"u8))
        {
            return "image/gif";
        }

        if (encoded.Length >= 12 && encoded[..4].SequenceEqual("RIFF"u8) && encoded[8..12].SequenceEqual("WEBP"u8))
        {
            return "image/webp";
        }

        return null;
    }

    public void Dispose()
    {
        bufferSlots.Dispose();
        processingSlots.Dispose();
    }
}
