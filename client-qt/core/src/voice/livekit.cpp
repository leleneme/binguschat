// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "voice/livekit.hpp"

#include "voice/protobuf.hpp"

#include <bit>
#include <cstddef>

namespace binguschat::core::detail::livekit {

namespace {

    using protobuf::Field;
    using protobuf::Reader;
    using protobuf::WireType;
    using protobuf::Writer;

    // Anything beyond these is dropped.
    constexpr std::size_t MAX_PARTICIPANTS = 1000;
    constexpr std::size_t MAX_TRACKS = 32;
    constexpr std::size_t MAX_ICE_SERVERS = 16;
    constexpr std::size_t MAX_ID_BYTES = 256;

    constexpr std::uint32_t SDK_CPP = 10;
    constexpr std::uint32_t PROTOCOL_VERSION = 18;

    // Calls `use` for each field. False when the message is malformed.
    template <typename Use>
    bool fields(std::string_view data, Use&& use)
    {
        Reader reader { data };

        while (auto field = reader.next()) {
            if (!use(*field)) {
                return false;
            }
        }

        return reader.ok();
    }

    bool text(const Field& field, std::string& out, std::size_t max = MAX_ID_BYTES)
    {
        if (field.type != WireType::BYTES || field.bytes.size() > max) {
            return false;
        }

        out = field.bytes;
        return true;
    }

    bool large_text(const Field& field, std::string& out)
    {
        return text(field, out, field.bytes.size());
    }

    template <typename T>
    bool number(const Field& field, T& out)
    {
        if (field.type != WireType::VARINT) {
            return false;
        }

        out = static_cast<T>(field.value);
        return true;
    }

    template <typename T>
    bool append(std::vector<T>& list, const Field& field, std::size_t max, bool (*parse)(std::string_view, T&))
    {
        T item { };

        if (field.type != WireType::BYTES || !parse(field.bytes, item)) {
            return false;
        }

        if (list.size() < max) {
            list.push_back(std::move(item));
        }

        return true;
    }

    bool parse_track(std::string_view data, TrackInfo& out)
    {
        return fields(data, [&](const Field& field) {
            switch (field.number) {
            case 1:
                return text(field, out.sid);
            case 2:
                return number(field, out.type);
            case 4:
                return number(field, out.muted);
            case 5:
                return number(field, out.width);
            case 6:
                return number(field, out.height);
            case 9:
                return number(field, out.source);
            default:
                return true;
            }
        });
    }

    bool parse_permission(std::string_view data, Permission& out)
    {
        return fields(data, [&](const Field& field) {
            if (field.number == 2) {
                return number(field, out.can_publish);
            }

            if (field.number != 9) {
                return true;
            }

            if (field.type == WireType::VARINT) {
                if (out.sources.size() < MAX_TRACKS) {
                    out.sources.push_back(static_cast<TrackSource>(field.value));
                }

                return true;
            }

            Reader packed { field.bytes };

            while (auto value = packed.packed()) {
                if (out.sources.size() < MAX_TRACKS) {
                    out.sources.push_back(static_cast<TrackSource>(*value));
                }
            }

            return true;
        });
    }

    bool parse_participant(std::string_view data, ParticipantInfo& out)
    {
        return fields(data, [&](const Field& field) {
            switch (field.number) {
            case 1:
                return text(field, out.sid);
            case 2:
                return text(field, out.identity);
            case 3:
                out.disconnected = field.value == 3;
                return true;
            case 4:
                return append(out.tracks, field, MAX_TRACKS, parse_track);
            case 10:
                return number(field, out.version);
            case 11:
                return parse_permission(field.bytes, out.permission.emplace());
            default:
                return true;
            }
        });
    }

    bool parse_ice_server(std::string_view data, IceServer& out)
    {
        return fields(data, [&](const Field& field) {
            switch (field.number) {
            case 1: {
                std::string url;

                if (!text(field, url, 2048)) {
                    return false;
                }

                if (out.urls.size() < MAX_ICE_SERVERS) {
                    out.urls.push_back(std::move(url));
                }

                return true;
            }
            case 2:
                return text(field, out.username, 2048);
            case 3:
                return text(field, out.credential, 2048);
            default:
                return true;
            }
        });
    }

    bool parse(std::string_view data, Join& out)
    {
        return fields(data, [&](const Field& field) {
            switch (field.number) {
            case 2:
                return parse_participant(field.bytes, out.participant);
            case 3:
                return append(out.others, field, MAX_PARTICIPANTS, parse_participant);
            case 5:
                return append(out.ice_servers, field, MAX_ICE_SERVERS, parse_ice_server);
            case 8:
                return fields(field.bytes, [&](const Field& setting) {
                    // force_relay: ClientConfigSetting.ENABLED
                    if (setting.number == 5) {
                        out.relay_only = setting.value == 2;
                    }

                    return true;
                });
            case 10:
                return number(field, out.ping_timeout);
            case 11:
                return number(field, out.ping_interval);
            default:
                return true;
            }
        });
    }

    bool parse(std::string_view data, Answer& out)
    {
        return fields(data, [&](const Field& field) {
            switch (field.number) {
            case 2:
                return large_text(field, out.sdp);
            case 3:
                return number(field, out.id);
            default:
                return true;
            }
        });
    }

    bool parse(std::string_view data, Trickle& out)
    {
        return fields(data, [&](const Field& field) { return field.number != 1 || text(field, out.candidate_init, 4096); });
    }

    bool parse(std::string_view data, ParticipantUpdate& out)
    {
        return fields(data, [&](const Field& field) { return field.number != 1 || append(out.participants, field, MAX_PARTICIPANTS, parse_participant); });
    }

    bool parse(std::string_view data, TrackPublished& out)
    {
        return fields(data, [&](const Field& field) {
            switch (field.number) {
            case 1:
                return text(field, out.cid);
            case 2:
                return parse_track(field.bytes, out.track);
            default:
                return true;
            }
        });
    }

    bool parse(std::string_view data, TrackUnpublished& out)
    {
        return fields(data, [&](const Field& field) { return field.number != 1 || text(field, out.sid); });
    }

    bool parse(std::string_view data, Leave& out)
    {
        return fields(data, [&](const Field& field) {
            switch (field.number) {
            case 2:
                return number(field, out.reason);
            case 3:
                out.disconnect = field.value == 0;
                return true;
            default:
                return true;
            }
        });
    }

    bool parse(std::string_view data, Mute& out)
    {
        return fields(data, [&](const Field& field) {
            switch (field.number) {
            case 1:
                return text(field, out.sid);
            case 2:
                return number(field, out.muted);
            default:
                return true;
            }
        });
    }

    bool parse_speaker(std::string_view data, Speaker& out)
    {
        return fields(data, [&](const Field& field) {
            switch (field.number) {
            case 1:
                return text(field, out.sid);
            case 2:
                out.level = std::bit_cast<float>(static_cast<std::uint32_t>(field.value));

                // Also drops NaN, which would break sorting.
                if (!(out.level >= 0 && out.level <= 1)) {
                    out.level = 0;
                }

                return field.type == WireType::FIXED32;
            case 3:
                return number(field, out.active);
            default:
                return true;
            }
        });
    }

    bool parse(std::string_view data, Speakers& out)
    {
        return fields(data, [&](const Field& field) { return field.number != 1 || append(out.speakers, field, MAX_PARTICIPANTS, parse_speaker); });
    }

    bool parse(std::string_view data, Pong& out)
    {
        return fields(data, [&](const Field& field) { return field.number != 1 || number(field, out.last_ping_timestamp); });
    }

    bool parse(std::string_view data, RequestResponse& out)
    {
        return fields(data, [&](const Field& field) {
            switch (field.number) {
            case 2:
                return number(field, out.reason);
            case 3:
                return text(field, out.message, 4096);
            case 5:
                return fields(field.bytes, [&](const Field& request) { return request.number != 1 || text(request, out.cid); });
            default:
                return true;
            }
        });
    }

    bool parse(std::string_view data, MediaSections& out)
    {
        return fields(data, [&](const Field& field) {
            switch (field.number) {
            case 1:
                return number(field, out.audios);
            case 2:
                return number(field, out.videos);
            default:
                return true;
            }
        });
    }

    bool parse_quality(std::string_view data, std::uint32_t& enabled)
    {
        std::uint32_t quality = 0;
        bool on = false;

        bool valid = fields(data, [&](const Field& field) {
            switch (field.number) {
            case 1:
                return number(field, quality);
            case 2:
                return number(field, on);
            default:
                return true;
            }
        });

        // LOW, MEDIUM and HIGH; OFF enables nothing.
        if (on && quality < 3) {
            enabled |= 1U << quality;
        }

        return valid;
    }

    // Every codec's qualities count: the one sent may not be the one asked for.
    bool parse(std::string_view data, SubscribedQualities& out)
    {
        std::uint32_t plain = 0;
        std::uint32_t per_codec = 0;
        bool codecs = false;

        bool valid = fields(data, [&](const Field& field) {
            switch (field.number) {
            case 1:
                return text(field, out.sid);
            case 2:
                return parse_quality(field.bytes, plain);
            case 3:
                codecs = true;
                return fields(field.bytes, [&](const Field& codec) { return codec.number != 2 || parse_quality(codec.bytes, per_codec); });
            default:
                return true;
            }
        });

        out.enabled = codecs ? per_codec : plain;
        return valid;
    }

    bool parse(std::string_view data, SubscriptionError& out)
    {
        return fields(data, [&](const Field& field) {
            switch (field.number) {
            case 1:
                return text(field, out.sid);
            case 2:
                return number(field, out.error);
            default:
                return true;
            }
        });
    }

    template <typename T>
    bool decode_as(const Field& field, ServerMessage& out)
    {
        T message { };

        if (field.type != WireType::BYTES || !parse(field.bytes, message)) {
            return false;
        }

        out = std::move(message);
        return true;
    }

    // A SignalRequest holding one message.
    std::string request(std::uint32_t field, const Writer& message)
    {
        return Writer { }.message(field, message).data();
    }

    // Padded, with the padding already escaped for a query.
    std::string base64url(std::string_view data)
    {
        constexpr std::string_view ALPHABET = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
        std::string out;

        for (std::size_t i = 0; i < data.size(); i += 3) {
            std::uint32_t block = 0;

            for (std::size_t j = 0; j < 3; ++j) {
                block = (block << 8) | (i + j < data.size() ? static_cast<unsigned char>(data[i + j]) : 0U);
            }

            for (std::size_t j = 0; j < 4; ++j) {
                if (i + j <= data.size()) {
                    out += ALPHABET[(block >> (18 - 6 * j)) & 63U];
                } else {
                    out += "%3D";
                }
            }
        }

        return out;
    }

} // namespace

std::optional<ServerMessage> decode(std::string_view data)
{
    ServerMessage message;

    bool valid = fields(data, [&](const Field& field) {
        switch (field.number) {
        case 1:
            return decode_as<Join>(field, message);
        case 2:
            return decode_as<Answer>(field, message);
        case 4:
            return decode_as<Trickle>(field, message);
        case 5:
            return decode_as<ParticipantUpdate>(field, message);
        case 6:
            return decode_as<TrackPublished>(field, message);
        case 8:
            return decode_as<Leave>(field, message);
        case 9:
            return decode_as<Mute>(field, message);
        case 10:
            return decode_as<Speakers>(field, message);
        case 14:
            return decode_as<SubscribedQualities>(field, message);
        case 17:
            return decode_as<TrackUnpublished>(field, message);
        case 20:
            return decode_as<Pong>(field, message);
        case 21:
            return decode_as<SubscriptionError>(field, message);
        case 22:
            return decode_as<RequestResponse>(field, message);
        case 25:
            return decode_as<MediaSections>(field, message);
        default:
            return true;
        }
    });

    if (!valid) {
        return std::nullopt;
    }

    return message;
}

std::string encode_offer(std::string_view sdp, std::uint32_t id)
{
    return request(1, Writer { }.bytes(1, "offer").bytes(2, sdp).number(3, id));
}

std::string encode_trickle(std::string_view candidate_init)
{
    return request(3, Writer { }.bytes(1, candidate_init));
}

std::string encode_add_microphone(std::string_view cid, bool muted)
{
    // stereo, and audio_features: TF_STEREO. DTX and RED stay on.
    constexpr std::string_view STEREO_FEATURE { "\0", 1 };

    return request(4,
        Writer { }
            .bytes(1, cid)
            .bytes(2, "microphone")
            .number(3, static_cast<std::uint64_t>(TrackType::AUDIO))
            .number(6, muted)
            .number(8, static_cast<std::uint64_t>(TrackSource::MICROPHONE))
            .number(12, 1)
            .bytes(17, STEREO_FEATURE));
}

std::string encode_add_screen_audio(std::string_view cid)
{
    // stereo, disable_dtx, and audio_features: TF_STEREO and TF_NO_DTX.
    constexpr std::string_view FEATURES { "\0\1", 2 };

    return request(4,
        Writer { }
            .bytes(1, cid)
            .bytes(2, "screen_audio")
            .number(3, static_cast<std::uint64_t>(TrackType::AUDIO))
            .number(7, 1)
            .number(8, static_cast<std::uint64_t>(TrackSource::SCREEN_SHARE_AUDIO))
            .number(12, 1)
            .bytes(17, FEATURES));
}

std::string encode_add_video(
    std::string_view cid, TrackSource source, std::uint32_t width, std::uint32_t height, std::span<const VideoLayer> layers)
{
    Writer track;
    track.bytes(1, cid)
        .bytes(2, source == TrackSource::CAMERA ? "camera" : "screen")
        .number(3, static_cast<std::uint64_t>(TrackType::VIDEO))
        .number(4, width)
        .number(5, height)
        .number(8, static_cast<std::uint64_t>(source));

    Writer codec;
    codec.bytes(1, "h264").bytes(2, cid);

    for (const auto& layer : layers) {
        Writer declared;
        declared.number(1, layer.quality).number(2, layer.width).number(3, layer.height).number(4, layer.bitrate);

        track.message(9, declared);
        codec.message(4, declared);
    }

    if (layers.size() > 1) {
        track.message(10, codec);
    }

    return request(4, track);
}

std::string encode_mute(std::string_view sid, bool muted)
{
    return request(5, Writer { }.bytes(1, sid).number(2, muted));
}

std::string encode_subscribe(std::string_view participant_sid, std::string_view track_sid, bool subscribe)
{
    Writer participant;
    participant.bytes(1, participant_sid).bytes(2, track_sid);

    return request(6, Writer { }.bytes(1, track_sid).number(2, subscribe).message(3, participant));
}

std::string encode_track_quality(std::string_view track_sid, std::uint32_t quality)
{
    return request(7, Writer { }.bytes(1, track_sid).number(4, quality));
}

std::string encode_leave()
{
    // reason: CLIENT_INITIATED, action: DISCONNECT
    return request(8, Writer { }.number(2, 1).number(3, 0));
}

std::string encode_ping(std::int64_t timestamp_ms, std::int64_t rtt_ms)
{
    return request(16, Writer { }.number(1, static_cast<std::uint64_t>(timestamp_ms)).number(2, static_cast<std::uint64_t>(rtt_ms)));
}

std::string join_url(std::string_view server)
{
    Writer client;
    client.number(1, SDK_CPP).number(3, PROTOCOL_VERSION);

    Writer settings;
    settings.number(1, 0);

    Writer join;
    join.message(1, client).message(2, settings);

    // WrappedJoinRequest, uncompressed.
    std::string wrapped = Writer { }.number(1, 0).message(2, join).data();

    while (server.ends_with('/')) {
        server.remove_suffix(1);
    }

    return std::string { server } + "/rtc/v1?join_request=" + base64url(wrapped);
}

} // namespace binguschat::core::detail::livekit
