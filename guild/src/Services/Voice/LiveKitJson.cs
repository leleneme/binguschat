// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;

namespace Binguschat.Guild.Services.Voice;

/// <summary>
/// Reads LiveKit's protobuf JSON, which may use either camelCase or snake_case field names, and
/// enums as names or numbers.
/// </summary>
public static class LiveKitJson
{
    private static readonly JsonSerializerOptions Options = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower,
        NumberHandling = JsonNumberHandling.AllowReadingFromString
    };

    public static T? Read<T>(string json) => Normalize(JsonNode.Parse(json)).Deserialize<T>(Options);

    private static JsonNode? Normalize(JsonNode? node)
    {
        switch (node)
        {
            case JsonObject properties:
                var result = new JsonObject();

                foreach (var (name, value) in properties)
                {
                    result[JsonNamingPolicy.SnakeCaseLower.ConvertName(name)] = Normalize(value?.DeepClone());
                }

                return result;

            case JsonArray items:
                var list = new JsonArray();

                foreach (var item in items)
                {
                    list.Add(Normalize(item?.DeepClone()));
                }

                return list;

            default:
                return node;
        }
    }
}

/// <summary>Reads a track source given as its name or its number.</summary>
public sealed class LiveKitSourceConverter : JsonConverter<string?>
{
    public override string? Read(ref Utf8JsonReader reader, Type typeToConvert, JsonSerializerOptions options) =>
        reader.TokenType switch
        {
            JsonTokenType.String => reader.GetString(),
            JsonTokenType.Number => reader.GetInt32() switch
            {
                1 => LiveKitSources.Camera,
                2 => LiveKitSources.Microphone,
                3 => LiveKitSources.ScreenShare,
                4 => LiveKitSources.ScreenShareAudio,
                _ => null
            },
            _ => null
        };

    public override void Write(Utf8JsonWriter writer, string? value, JsonSerializerOptions options) => writer.WriteStringValue(value);
}

/// <summary>Reads an enum field given as its name or its number, keeping the text.</summary>
public sealed class LiveKitEnumConverter : JsonConverter<string?>
{
    public override string? Read(ref Utf8JsonReader reader, Type typeToConvert, JsonSerializerOptions options) =>
        reader.TokenType switch
        {
            JsonTokenType.String => reader.GetString(),
            JsonTokenType.Number => reader.GetInt32().ToString(System.Globalization.CultureInfo.InvariantCulture),
            _ => null
        };

    public override void Write(Utf8JsonWriter writer, string? value, JsonSerializerOptions options) => writer.WriteStringValue(value);
}
