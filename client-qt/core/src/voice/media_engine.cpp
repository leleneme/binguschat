// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "voice/media_engine.hpp"

#include "binguschat_voice.h"

namespace binguschat::core::detail::media {

struct MediaEngine::Impl {
    Sink sink;
    BvEngine* engine = nullptr;

    Impl() = default;
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(Impl&&) = delete;

    // While the sink still exists.
    ~Impl()
    {
        if (engine != nullptr) {
            bv_engine_free(engine);
        }
    }
};

namespace {

    std::string text(const char* value)
    {
        return value != nullptr ? value : "";
    }

    AudioKind from_c(BvAudioKind kind)
    {
        return kind == BV_AUDIO_INPUT ? AudioKind::INPUT : AudioKind::OUTPUT;
    }

    BvAudioKind to_c(AudioKind kind)
    {
        return kind == AudioKind::INPUT ? BV_AUDIO_INPUT : BV_AUDIO_OUTPUT;
    }

    std::string error_code(BvErrorCode code)
    {
        switch (code) {
        case BV_ERROR_NEGOTIATION_FAILED:
            return "negotiation_failed";
        case BV_ERROR_AUDIO_UNAVAILABLE:
            return "audio_unavailable";
        case BV_ERROR_DEVICE_NOT_FOUND:
            return "device_not_found";
        case BV_ERROR_DEVICE_FAILED:
            return "device_failed";
        case BV_ERROR_INVALID_ARGUMENT:
            return "invalid_argument";
        }

        return "voice_failed";
    }

    std::optional<Event> convert(const BvEvent& event)
    {
        Event out { .connection = event.connection, .data = { } };

        switch (event.kind) {
        case BV_EVENT_OFFER:
            out.data = Offer { text(event.data.offer.sdp) };
            return out;
        case BV_EVENT_CANDIDATE:
            out.data = Candidate { text(event.data.candidate.mid), event.data.candidate.line, text(event.data.candidate.candidate) };
            return out;
        case BV_EVENT_CONNECTION_STATE:
            out.data = event.data.connection_state == BV_CONNECTION_CONNECTED ? ConnectionState::CONNECTED
                : event.data.connection_state == BV_CONNECTION_INTERRUPTED    ? ConnectionState::INTERRUPTED
                                                                              : ConnectionState::FAILED;
            return out;
        case BV_EVENT_REMOTE_TRACK_ADDED:
            out.data = TrackAdded { text(event.data.remote_track.track), text(event.data.remote_track.stream), event.data.remote_track.audio };
            return out;
        case BV_EVENT_REMOTE_TRACK_REMOVED:
            out.data = TrackRemoved { text(event.data.remote_track.track) };
            return out;
        case BV_EVENT_AUDIO_DEVICES: {
            const auto& list = event.data.audio_devices;
            Devices devices { .request = list.request, .kind = from_c(list.kind), .names = { }, .current = std::nullopt };

            for (std::size_t i = 0; i < list.count; ++i) {
                devices.names.push_back(text(list.names[i]));
            }

            if (list.current >= 0 && static_cast<std::size_t>(list.current) < devices.names.size()) {
                devices.current = devices.names[static_cast<std::size_t>(list.current)];
            }

            out.data = std::move(devices);
            return out;
        }
        case BV_EVENT_ERROR:
            out.data = Error { event.data.error.request, error_code(event.data.error.code), text(event.data.error.message) };
            return out;
        }

        return std::nullopt;
    }

} // namespace

bool MediaEngine::supported() noexcept
{
    return true;
}

std::unique_ptr<MediaEngine> MediaEngine::create(Sink sink)
{
    auto impl = std::make_unique<Impl>();
    impl->sink = std::move(sink);

    impl->engine = bv_engine_new(
        [](void* user, const BvEvent* event) noexcept {
            try {
                if (auto converted = convert(*event)) {
                    static_cast<Impl*>(user)->sink(std::move(*converted));
                }
            } catch (...) {
                // Out of memory: the event is lost, and the call's timeouts notice.
            }
        },
        impl.get());

    if (impl->engine == nullptr) {
        return nullptr;
    }

    return std::unique_ptr<MediaEngine> { new MediaEngine { std::move(impl) } };
}

MediaEngine::MediaEngine(std::unique_ptr<Impl> impl)
    : impl_ { std::move(impl) }
{
}

MediaEngine::~MediaEngine() = default;

void MediaEngine::open(std::uint64_t connection, const std::vector<livekit::IceServer>& servers, bool relay_only)
{
    std::vector<std::vector<const char*>> urls;
    std::vector<BvIceServer> ice;

    for (const auto& server : servers) {
        auto& list = urls.emplace_back();

        for (const auto& url : server.urls) {
            list.push_back(url.c_str());
        }
    }

    for (std::size_t i = 0; i < servers.size(); ++i) {
        ice.push_back({ urls[i].data(), urls[i].size(), servers[i].username.c_str(), servers[i].credential.c_str() });
    }

    BvConnectionOptions options { ice.data(), ice.size(), relay_only };
    bv_open(impl_->engine, connection, &options);
}

void MediaEngine::close()
{
    bv_close(impl_->engine);
}

void MediaEngine::add_microphone(const std::string& track)
{
    bv_add_microphone(impl_->engine, track.c_str());
}

void MediaEngine::remove_track(const std::string& track)
{
    bv_remove_track(impl_->engine, track.c_str());
}

void MediaEngine::add_receivers(std::uint32_t audio, std::uint32_t video)
{
    bv_add_receivers(impl_->engine, audio, video);
}

void MediaEngine::create_offer()
{
    bv_create_offer(impl_->engine);
}

void MediaEngine::set_answer(const std::string& sdp)
{
    bv_set_answer(impl_->engine, sdp.c_str());
}

void MediaEngine::add_candidate(const std::string& mid, std::int32_t line, const std::string& candidate)
{
    bv_add_candidate(impl_->engine, mid.c_str(), line, candidate.c_str());
}

void MediaEngine::set_track_volume(const std::string& track, float volume)
{
    bv_set_track_volume(impl_->engine, track.c_str(), volume);
}

void MediaEngine::set_muted(bool muted)
{
    bv_set_muted(impl_->engine, muted);
}

void MediaEngine::set_deafened(bool deafened)
{
    bv_set_deafened(impl_->engine, deafened);
}

void MediaEngine::set_noise_suppression(NoiseSuppression suppression)
{
    BvNoiseSuppression level = suppression == NoiseSuppression::OFF ? BV_NOISE_SUPPRESSION_OFF
        : suppression == NoiseSuppression::LOW                      ? BV_NOISE_SUPPRESSION_LOW
                                                                    : BV_NOISE_SUPPRESSION_HIGH;

    bv_set_noise_suppression(impl_->engine, level);
}

void MediaEngine::set_input_sensitivity(bool automatic, float threshold_db)
{
    bv_set_input_sensitivity(impl_->engine, automatic, threshold_db);
}

void MediaEngine::list_audio_devices(AudioKind kind, std::uint64_t request)
{
    bv_list_audio_devices(impl_->engine, to_c(kind), request);
}

void MediaEngine::select_audio_device(AudioKind kind, const std::string& name, std::uint64_t request)
{
    bv_select_audio_device(impl_->engine, to_c(kind), name.c_str(), request);
}

} // namespace binguschat::core::detail::media
