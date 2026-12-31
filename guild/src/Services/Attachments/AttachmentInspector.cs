// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Buffers.Binary;
using System.Text;

namespace Binguschat.Guild.Services.Attachments;

public sealed record InspectedFile(string ContentType, int? Width, int? Height)
{
    public bool IsImage => Width is not null;
}

/// <summary>
/// Decides how a file may be served, from its bytes alone. Only PNG, JPEG, GIF and WebP with readable
/// dimensions count as images. MP4, QuickTime, WebM, Matroska and AVI are videos, and everything else, SVG and
/// HTML included, is application/octet-stream; both are only ever served as a download.
/// </summary>
public static class AttachmentInspector
{
    public const string Binary = "application/octet-stream";

    // Large EXIF blocks can push a JPEG's size marker deep into the file.
    private const int HeaderBytes = 512 * 1024;
    private const int MaxDimension = 65535;

    // A Matroska header names its format within its first few elements.
    private const int MatroskaHeaderBytes = 64;

    public static async Task<InspectedFile> InspectAsync(string path, CancellationToken cancellationToken)
    {
        await using var file = File.OpenRead(path);
        var buffer = new byte[Math.Min(HeaderBytes, file.Length)];
        await file.ReadExactlyAsync(buffer, cancellationToken);

        return Inspect(buffer);
    }

    public static InspectedFile Inspect(ReadOnlySpan<byte> header)
    {
        var (type, size) = Png(header) is { } png ? ("image/png", png)
            : Gif(header) is { } gif ? ("image/gif", gif)
            : WebP(header) is { } webp ? ("image/webp", webp)
            : Jpeg(header) is { } jpeg ? ("image/jpeg", jpeg)
            : (Binary, ((int, int)?)null);

        if (size is not var (width, height) || width is < 1 or > MaxDimension || height is < 1 or > MaxDimension)
        {
            // Videos get no dimensions: having them is what makes an attachment an image.
            return new InspectedFile(IsoMedia(header) ?? Matroska(header) ?? Avi(header) ?? Binary, null, null);
        }

        return new InspectedFile(type, width, height);
    }

    private static (int, int)? Png(ReadOnlySpan<byte> data) =>
        data.Length >= 24 && data[..8].SequenceEqual(new byte[] { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A }) &&
        data[12..16].SequenceEqual("IHDR"u8)
            ? ((int)BinaryPrimitives.ReadUInt32BigEndian(data[16..20]), (int)BinaryPrimitives.ReadUInt32BigEndian(data[20..24]))
            : null;

    private static (int, int)? Gif(ReadOnlySpan<byte> data) =>
        data.Length >= 10 && (data[..6].SequenceEqual("GIF87a"u8) || data[..6].SequenceEqual("GIF89a"u8))
            ? (BinaryPrimitives.ReadUInt16LittleEndian(data[6..8]), BinaryPrimitives.ReadUInt16LittleEndian(data[8..10]))
            : null;

    private static (int, int)? WebP(ReadOnlySpan<byte> data)
    {
        if (data.Length < 30 || !data[..4].SequenceEqual("RIFF"u8) || !data[8..12].SequenceEqual("WEBP"u8))
        {
            return null;
        }

        var chunk = Encoding.ASCII.GetString(data[12..16]);

        return chunk switch
        {
            // Lossy: 14-bit sizes after the key-frame start code.
            "VP8 " when data[23] == 0x9D && data[24] == 0x01 && data[25] == 0x2A =>
                (BinaryPrimitives.ReadUInt16LittleEndian(data[26..28]) & 0x3FFF, BinaryPrimitives.ReadUInt16LittleEndian(data[28..30]) & 0x3FFF),
            // Lossless: 14-bit sizes minus one, packed after the 0x2F signature.
            "VP8L" when data[20] == 0x2F => LosslessSize(BinaryPrimitives.ReadUInt32LittleEndian(data[21..25])),
            // Extended: 24-bit canvas sizes minus one.
            "VP8X" => (Read24(data[24..27]) + 1, Read24(data[27..30]) + 1),
            _ => null
        };

        static (int, int) LosslessSize(uint bits) => ((int)(bits & 0x3FFF) + 1, (int)((bits >> 14) & 0x3FFF) + 1);

        static int Read24(ReadOnlySpan<byte> bytes) => bytes[0] | (bytes[1] << 8) | (bytes[2] << 16);
    }

    private static (int, int)? Jpeg(ReadOnlySpan<byte> data)
    {
        if (data.Length < 4 || data[0] != 0xFF || data[1] != 0xD8)
        {
            return null;
        }

        int offset = 2;

        while (offset + 4 <= data.Length)
        {
            if (data[offset] != 0xFF)
            {
                return null;
            }

            byte marker = data[offset + 1];

            if (marker == 0xFF)
            {
                offset++;
                continue;
            }

            if (marker is 0x01 or (>= 0xD0 and <= 0xD7))
            {
                offset += 2;
                continue;
            }

            int length = BinaryPrimitives.ReadUInt16BigEndian(data[(offset + 2)..(offset + 4)]);

            if (length < 2)
            {
                return null;
            }

            // SOF0–SOF15, except DHT (C4), JPG (C8) and DAC (CC).
            if (marker is >= 0xC0 and <= 0xCF and not 0xC4 and not 0xC8 and not 0xCC)
            {
                if (offset + 9 > data.Length)
                {
                    return null;
                }

                int height = BinaryPrimitives.ReadUInt16BigEndian(data[(offset + 5)..(offset + 7)]);
                int width = BinaryPrimitives.ReadUInt16BigEndian(data[(offset + 7)..(offset + 9)]);
                return (width, height);
            }

            if (marker == 0xDA)
            {
                return null;
            }

            offset += 2 + length;
        }

        return null;
    }

    private static string? IsoMedia(ReadOnlySpan<byte> data)
    {
        if (data.Length < 12 || !data[4..8].SequenceEqual("ftyp"u8))
        {
            return null;
        }

        var brand = Encoding.ASCII.GetString(data[8..12]);

        // HEIC and AVIF pictures and M4A audio share this container, so only brands known to be video count.
        return brand switch
        {
            "qt  " => "video/quicktime",
            "mp41" or "mp42" or "avc1" or "dash" or "M4V " or "MSNV" => "video/mp4",
            _ when brand.StartsWith("iso", StringComparison.Ordinal) || brand.StartsWith("3g", StringComparison.Ordinal) => "video/mp4",
            _ => null
        };
    }

    private static string? Matroska(ReadOnlySpan<byte> data)
    {
        if (data.Length < MatroskaHeaderBytes || !data[..4].SequenceEqual(new byte[] { 0x1A, 0x45, 0xDF, 0xA3 }))
        {
            return null;
        }

        // The DocType element: its ID, one byte of length, then the name.
        var header = data[..MatroskaHeaderBytes];
        int element = header.IndexOf(new byte[] { 0x42, 0x82 });

        if (element < 0 || element + 3 > header.Length)
        {
            return null;
        }

        var name = header[(element + 3)..];

        return name.StartsWith("webm"u8) ? "video/webm"
            : name.StartsWith("matroska"u8) ? "video/matroska"
            : null;
    }

    private static string? Avi(ReadOnlySpan<byte> data) =>
        data.Length >= 12 && data[..4].SequenceEqual("RIFF"u8) && data[8..12].SequenceEqual("AVI "u8)
            ? "video/vnd.avi"
            : null;

    /// <summary>
    /// A filename that is safe to store and send back: no directories, control or reserved characters,
    /// leading/trailing dots or spaces, at most 200 characters. Falls back to "file".
    /// </summary>
    public static string CleanFilename(string? name)
    {
        var raw = (name ?? "").Split('/', '\\')[^1];
        var builder = new StringBuilder();

        foreach (var rune in raw.EnumerateRunes())
        {
            if (Rune.IsControl(rune) || rune.Value is '<' or '>' or ':' or '"' or '|' or '?' or '*' ||
                Rune.GetUnicodeCategory(rune) is System.Globalization.UnicodeCategory.Format)
            {
                continue;
            }

            builder.Append(rune.ToString());
        }

        var cleaned = builder.ToString().Trim().Trim('.').Trim();
        var runes = cleaned.EnumerateRunes().Take(200).Select(rune => rune.ToString());
        cleaned = string.Concat(runes);

        return cleaned.Length == 0 ? "file" : cleaned;
    }
}
