// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Buffers.Binary;
using System.Text;

namespace Binguschat.Guild.Services.Attachments;

/// <summary>
/// Recognizes MP4, QuickTime, WebM and Matroska files with a video track, and reads the size it is shown at.
/// Files come from users, so every length is checked and the number of parts read is limited.
/// </summary>
public static class VideoInspector
{
    private const int MaxParts = 5000;

    /// <summary>The video's type and size, or null for any other file.</summary>
    public static InspectedFile? Inspect(Stream file)
    {
        try
        {
            var start = Read(file, 0, 12);

            return start.AsSpan(4, 4).SequenceEqual("ftyp"u8) ? Mp4(file, start)
                : BinaryPrimitives.ReadUInt32BigEndian(start) == Ebml.Header ? Matroska(file)
                : null;
        }
        catch (InvalidDataException)
        {
            return null;
        }
    }

    private static InspectedFile? Mp4(Stream file, byte[] start)
    {
        var parts = new Parts();
        var type = start.AsSpan(8, 4).SequenceEqual("qt  "u8) ? "video/quicktime" : "video/mp4";

        foreach (var movie in Boxes(file, 0, file.Length, parts).Where(box => box.Type == "moov"))
        {
            foreach (var track in Boxes(file, movie.Start, movie.End, parts).Where(box => box.Type == "trak"))
            {
                (int Width, int Height)? size = null;
                bool video = false;

                foreach (var box in Boxes(file, track.Start, track.End, parts))
                {
                    if (box.Type == "tkhd")
                    {
                        size = TrackSize(file, box);
                    }
                    else if (box.Type == "mdia")
                    {
                        video = Boxes(file, box.Start, box.End, parts).Any(item => item.Type == "hdlr" && item.End - item.Start >= 12 &&
                            Read(file, item.Start + 8, 4).AsSpan().SequenceEqual("vide"u8));
                    }
                }

                if (video && size is var (width, height) && AttachmentInspector.IsSize(width, height))
                {
                    return new InspectedFile(type, width, height);
                }
            }
        }

        return null;
    }

    // The box ends with a 3x3 matrix, then the width and height as 16.16 numbers.
    private static (int, int)? TrackSize(Stream file, Box box)
    {
        const int Length = 44;

        if (box.End - box.Start < Length)
        {
            return null;
        }

        var data = Read(file, box.End - Length, Length);
        int width = (int)(BinaryPrimitives.ReadUInt32BigEndian(data.AsSpan(36)) >> 16);
        int height = (int)(BinaryPrimitives.ReadUInt32BigEndian(data.AsSpan(40)) >> 16);

        // Phones store upright videos on their side, with a matrix that turns them.
        bool turned = BinaryPrimitives.ReadInt32BigEndian(data) == 0 && BinaryPrimitives.ReadInt32BigEndian(data.AsSpan(4)) != 0;
        return turned ? (height, width) : (width, height);
    }

    private static IEnumerable<Box> Boxes(Stream file, long start, long end, Parts parts)
    {
        while (end - start >= 8 && parts.Next())
        {
            var header = Read(file, start, 8);
            long length = BinaryPrimitives.ReadUInt32BigEndian(header);
            int headerLength = 8;

            if (length == 1)
            {
                length = BinaryPrimitives.ReadInt64BigEndian(Read(file, start + 8, 8));
                headerLength = 16;
            }
            else if (length == 0)
            {
                length = end - start;
            }

            if (length < headerLength || length > end - start)
            {
                yield break;
            }

            yield return new Box(Encoding.Latin1.GetString(header, 4, 4), start + headerLength, start + length);
            start += length;
        }
    }

    private static InspectedFile? Matroska(Stream file)
    {
        var parts = new Parts();
        var type = "video/x-matroska";

        foreach (var top in Elements(file, 0, file.Length, parts))
        {
            if (top.Id == Ebml.Header)
            {
                var name = Elements(file, top.Start, top.End, parts).FirstOrDefault(item => item.Id == Ebml.DocType);

                if (name is not null && name.End - name.Start == 4 && Read(file, name.Start, 4).AsSpan().SequenceEqual("webm"u8))
                {
                    type = "video/webm";
                }
            }
            else if (top.Id == Ebml.Segment)
            {
                // The tracks come before the first cluster of frames.
                var tracks = Elements(file, top.Start, top.End, parts).TakeWhile(item => item.Id != Ebml.Cluster)
                    .FirstOrDefault(item => item.Id == Ebml.Tracks);

                if (tracks is null)
                {
                    return null;
                }

                foreach (var track in Elements(file, tracks.Start, tracks.End, parts).Where(item => item.Id == Ebml.TrackEntry))
                {
                    if (Elements(file, track.Start, track.End, parts).FirstOrDefault(item => item.Id == Ebml.Video) is not { } video)
                    {
                        continue;
                    }

                    long width = 0;
                    long height = 0;

                    foreach (var item in Elements(file, video.Start, video.End, parts))
                    {
                        width = item.Id == Ebml.PixelWidth ? Number(file, item) : width;
                        height = item.Id == Ebml.PixelHeight ? Number(file, item) : height;
                    }

                    return AttachmentInspector.IsSize(width, height) ? new InspectedFile(type, (int)width, (int)height) : null;
                }

                return null;
            }
        }

        return null;
    }

    private static IEnumerable<Element> Elements(Stream file, long start, long end, Parts parts)
    {
        while (start < end && parts.Next())
        {
            var (id, idLength) = VariableNumber(file, start, end, keepMarker: true);
            var (length, lengthLength) = VariableNumber(file, start + idLength, end, keepMarker: false);
            long content = start + idLength + lengthLength;

            // All ones: written before the length was known, up to the end of what holds it.
            if (length == (1L << (7 * lengthLength)) - 1)
            {
                length = end - content;
            }

            if (length > end - content)
            {
                // The part goes on past a cut-off file.
                length = end - content;
            }

            yield return new Element(id, content, content + length);
            start = content + length;
        }
    }

    // A number whose first byte says, by its leading zeros, how many bytes it takes.
    private static (long Value, int Length) VariableNumber(Stream file, long at, long end, bool keepMarker)
    {
        if (at >= end)
        {
            throw new InvalidDataException();
        }

        byte first = Read(file, at, 1)[0];
        int length = System.Numerics.BitOperations.LeadingZeroCount(first) - 23;

        if (length > 8 || length > end - at)
        {
            throw new InvalidDataException();
        }

        long value = keepMarker ? first : first & (0xFF >> length);

        foreach (byte next in length > 1 ? Read(file, at + 1, length - 1) : [])
        {
            value = (value << 8) | next;
        }

        return (value, length);
    }

    private static long Number(Stream file, Element element)
    {
        long length = element.End - element.Start;

        if (length is < 1 or > 4)
        {
            return 0;
        }

        return Read(file, element.Start, (int)length).Aggregate(0L, (value, next) => (value << 8) | next);
    }

    private static byte[] Read(Stream file, long at, int count)
    {
        if (at < 0 || at > file.Length - count)
        {
            throw new InvalidDataException();
        }

        var data = new byte[count];
        file.Position = at;
        file.ReadExactly(data);
        return data;
    }

    private sealed record Box(string Type, long Start, long End);

    private sealed record Element(long Id, long Start, long End);

    private sealed class Parts
    {
        private int read;

        public bool Next() => ++read <= MaxParts;
    }

    private static class Ebml
    {
        public const uint Header = 0x1A45DFA3;
        public const long DocType = 0x4282;
        public const long Segment = 0x18538067;
        public const long Cluster = 0x1F43B675;
        public const long Tracks = 0x1654AE6B;
        public const long TrackEntry = 0xAE;
        public const long Video = 0xE0;
        public const long PixelWidth = 0xB0;
        public const long PixelHeight = 0xBA;
    }
}
