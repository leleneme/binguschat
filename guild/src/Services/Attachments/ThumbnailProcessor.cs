// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using NetVips;

namespace Binguschat.Guild.Services.Attachments;

/// <summary>Makes the JPEG an uploader sends for a video safe to serve: a small one without metadata.</summary>
public sealed class ThumbnailProcessor : IDisposable
{
    public const int MaxUploadBytes = 1024 * 1024;
    public const int MaxWidth = 800;
    public const int MaxHeight = 600;

    public static readonly ApiFailure Busy = new(503, "service_busy", "The server is busy, try again shortly", RetryAfter: 5);
    public static readonly ApiFailure InvalidImage = new(400, "invalid_image", "Image is malformed or unsupported");
    public static readonly ApiFailure TooManyPixels = new(422, "image_too_large", "Image must contain at most 16 megapixels");
    public static readonly ApiFailure TooLarge = new(413, "request_too_large", "Thumbnail exceeds the 1 MiB upload limit");

    private const long MaxPixels = 16_000_000;
    private const int ProcessingSlots = 2;
    private static readonly TimeSpan QueueTimeout = TimeSpan.FromSeconds(4);

    private readonly SemaphoreSlim slots = new(ProcessingSlots);

    public async Task<Outcome<byte[]>> ProcessAsync(Stream input, CancellationToken cancellationToken)
    {
        using var buffer = new MemoryStream();
        var chunk = new byte[81920];
        int count;

        while ((count = await input.ReadAsync(chunk, cancellationToken)) > 0)
        {
            if (buffer.Length + count > MaxUploadBytes)
            {
                return Outcome<byte[]>.Fail(TooLarge);
            }

            buffer.Write(chunk, 0, count);
        }

        if (!await slots.WaitAsync(QueueTimeout, cancellationToken))
        {
            return Outcome<byte[]>.Fail(Busy);
        }

        try
        {
            var encoded = buffer.ToArray();
            return await Task.Run(() => Transform(encoded), cancellationToken);
        }
        finally
        {
            slots.Release();
        }
    }

    private static Outcome<byte[]> Transform(byte[] encoded)
    {
        if (!encoded.AsSpan().StartsWith(new byte[] { 0xff, 0xd8, 0xff }))
        {
            return Outcome<byte[]>.Fail(InvalidImage);
        }

        try
        {
            using var image = Image.JpegloadBuffer(encoded, failOn: Enums.FailOn.Warning);

            if ((long)image.Width * image.Height > MaxPixels)
            {
                return Outcome<byte[]>.Fail(TooManyPixels);
            }

            using var small = image.ThumbnailImage(MaxWidth, height: MaxHeight, size: Enums.Size.Down);
            using var color = small.Colourspace(Enums.Interpretation.Srgb);

            return Outcome<byte[]>.Success(color.JpegsaveBuffer(q: 80, keep: Enums.ForeignKeep.None));
        }
        catch (VipsException)
        {
            return Outcome<byte[]>.Fail(InvalidImage);
        }
    }

    public void Dispose() => slots.Dispose();
}
