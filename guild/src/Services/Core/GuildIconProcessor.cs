// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Buffers.Binary;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using NetVips;

namespace Binguschat.Guild.Services.Core;

/// <summary>Normalizes an uploaded guild icon to a 500x500 lossless WebP without metadata.</summary>
public sealed class GuildIconProcessor : IDisposable
{
    public const int MaxUploadBytes = 5 * 1024 * 1024;
    public const int Size = 500;

    public static readonly ApiFailure Busy = new(503, "service_busy", "The server is busy, try again shortly", RetryAfter: 5);
    public static readonly ApiFailure InvalidImage = new(400, "invalid_image", "Image is malformed or unsupported");
    public static readonly ApiFailure UnsupportedImage = new(415, "unsupported_media_type", "Content-Type must match PNG, JPEG or WebP image data");
    public static readonly ApiFailure NotSquare = new(422, "image_not_square", "Image must be square; crop it before uploading");
    public static readonly ApiFailure TooManyPixels = new(422, "image_too_large", "Image must contain at most 16 megapixels");
    public static readonly ApiFailure Animated = new(422, "animated_image", "Animated images are not supported");
    public static readonly ApiFailure TooLarge = new(413, "request_too_large", "Icon exceeds the 5 MiB upload limit");

    private const long MaxPixels = 16_000_000;
    private const int BufferSlots = 4;
    private const int ProcessingSlots = 1;
    private static readonly TimeSpan QueueTimeout = TimeSpan.FromSeconds(4);

    // Uploads are buffered before taking a processing slot so slow clients cannot hold one.
    private readonly SemaphoreSlim bufferSlots = new(BufferSlots);
    private readonly SemaphoreSlim processingSlots = new(ProcessingSlots);

    public GuildIconProcessor()
    {
        Cache.Max = 0;
        NetVips.NetVips.Concurrency = Math.Min(Environment.ProcessorCount, 2);
    }

    public async Task<Outcome<byte[]>> ProcessAsync(Stream input, string contentType, CancellationToken cancellationToken)
    {
        if (!await bufferSlots.WaitAsync(QueueTimeout, cancellationToken))
        {
            return Outcome<byte[]>.Fail(Busy);
        }

        try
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

            if (!await processingSlots.WaitAsync(QueueTimeout, cancellationToken))
            {
                return Outcome<byte[]>.Fail(Busy);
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

    private static Outcome<byte[]> Transform(byte[] encoded, string contentType, CancellationToken cancellationToken)
    {
        var format = DetectFormat(encoded);

        if (format is null)
        {
            return Outcome<byte[]>.Fail(InvalidImage);
        }

        if (!string.Equals(format, contentType, StringComparison.OrdinalIgnoreCase))
        {
            return Outcome<byte[]>.Fail(UnsupportedImage);
        }

        if (HasAnimation(encoded, format))
        {
            return Outcome<byte[]>.Fail(Animated);
        }

        try
        {
            // Explicit loaders prevent other formats (such as SVG) from invoking a different decoder.
            using var image = format switch
            {
                "image/png" => Image.PngloadBuffer(encoded, access: Enums.Access.Sequential, failOn: Enums.FailOn.Warning),
                "image/jpeg" => Image.JpegloadBuffer(encoded, access: Enums.Access.Sequential, failOn: Enums.FailOn.Warning),
                _ => Image.WebploadBuffer(encoded, access: Enums.Access.Sequential, failOn: Enums.FailOn.Warning)
            };

            if ((long)image.Width * image.Height > MaxPixels)
            {
                return Outcome<byte[]>.Fail(TooManyPixels);
            }

            if (image.Width != image.Height)
            {
                return Outcome<byte[]>.Fail(NotSquare);
            }

            using var oriented = image.Autorot();
            // Nearest-neighbour sampling discards pixels, so convert colour only after resizing.
            using var resized = oriented.Resize((double)Size / oriented.Width, kernel: Enums.Kernel.Nearest);

            using var colour = resized.GetTypeOf("icc-profile-data") != 0
                ? resized.IccTransform("srgb", embedded: true)
                : resized.Colourspace(Enums.Interpretation.Srgb);
            using var pixels = colour.Cast(Enums.BandFormat.Uchar, shift: true);
            using var cancellation = cancellationToken.Register(() => pixels.SetKill(true));

            var output = pixels.WebpsaveBuffer(lossless: true, effort: 4, keep: Enums.ForeignKeep.None);
            cancellationToken.ThrowIfCancellationRequested();

            return Outcome<byte[]>.Success(output);
        }
        catch (VipsException) when (cancellationToken.IsCancellationRequested)
        {
            throw new OperationCanceledException(cancellationToken);
        }
        catch (VipsException)
        {
            return Outcome<byte[]>.Fail(InvalidImage);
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

        if (encoded.Length >= 12 && encoded[..4].SequenceEqual("RIFF"u8) && encoded[8..12].SequenceEqual("WEBP"u8))
        {
            return "image/webp";
        }

        return null;
    }

    private static bool HasAnimation(byte[] encoded, string format)
    {
        // Check container chunks before decoding, including single-frame APNG/WebP animations.
        int offset = format == "image/png" ? 8 : format == "image/webp" ? 12 : encoded.Length;
        bool png = format == "image/png";

        while (offset <= encoded.Length - (png ? 12 : 8))
        {
            var header = encoded.AsSpan(offset, 8);
            var type = png ? header[4..8] : header[..4];
            uint length = png
                ? BinaryPrimitives.ReadUInt32BigEndian(header[..4])
                : BinaryPrimitives.ReadUInt32LittleEndian(header[4..8]);

            if (type.SequenceEqual("acTL"u8) || type.SequenceEqual("ANIM"u8) || type.SequenceEqual("ANMF"u8))
            {
                return true;
            }

            long next = offset + (long)length + (png ? 12 : 8) + (png ? 0 : length % 2);

            if (next > encoded.Length)
            {
                break;
            }

            offset = (int)next;
        }

        return false;
    }

    public void Dispose()
    {
        bufferSlots.Dispose();
        processingSlots.Dispose();
    }
}
