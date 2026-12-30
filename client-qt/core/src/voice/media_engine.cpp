// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "voice/media_engine.hpp"

#include "voice/app_audio.hpp"

#include "binguschat/core/log.hpp"

#include "binguschat_voice.h"

namespace binguschat::core::detail::media {

static_assert(APP_AUDIO_SAMPLES == 2 * BV_SCREEN_AUDIO_FRAME);

struct MediaEngine::Impl {
    Sink sink;
    FrameSink frames;
    BvEngine* engine = nullptr;

    Impl() = default;
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(Impl&&) = delete;

    ~Impl()
    {
        if (engine != nullptr) {
            bv_engine_free(engine);
        }
    }
};

namespace {

    std::string_view view(const char* value)
    {
        return value != nullptr ? value : "";
    }

    std::string text(const char* value)
    {
        return std::string { view(value) };
    }

    AudioKind from_c(BvAudioKind kind)
    {
        return kind == BV_AUDIO_INPUT ? AudioKind::INPUT : AudioKind::OUTPUT;
    }

    BvAudioKind to_c(AudioKind kind)
    {
        return kind == AudioKind::INPUT ? BV_AUDIO_INPUT : BV_AUDIO_OUTPUT;
    }

    BvVideoSource to_c(VideoSource source)
    {
        return source == VideoSource::CAMERA ? BV_VIDEO_CAMERA : BV_VIDEO_SCREEN;
    }

    BvPixelFormat to_c(PixelFormat format)
    {
        switch (format) {
        case PixelFormat::I420:
            return BV_PIXEL_I420;
        case PixelFormat::NV12:
            return BV_PIXEL_NV12;
        case PixelFormat::YUY2:
            return BV_PIXEL_YUY2;
        case PixelFormat::UYVY:
            return BV_PIXEL_UYVY;
        case PixelFormat::BGRA:
            return BV_PIXEL_BGRA;
        case PixelFormat::RGBA:
            break;
        }

        return BV_PIXEL_RGBA;
    }

    BvNoiseSuppression to_c(NoiseSuppression suppression)
    {
        switch (suppression) {
        case NoiseSuppression::OFF:
            return BV_NOISE_SUPPRESSION_OFF;
        case NoiseSuppression::LOW:
            return BV_NOISE_SUPPRESSION_LOW;
        case NoiseSuppression::HIGH:
            break;
        }

        return BV_NOISE_SUPPRESSION_HIGH;
    }

    BvMicrophoneCheck to_c(MicrophoneCheck mode)
    {
        switch (mode) {
        case MicrophoneCheck::LISTEN:
            return BV_MICROPHONE_CHECK_LISTEN;
        case MicrophoneCheck::METER:
            return BV_MICROPHONE_CHECK_METER;
        case MicrophoneCheck::OFF:
            break;
        }

        return BV_MICROPHONE_CHECK_OFF;
    }

    ConnectionState from_c(BvConnectionState state)
    {
        switch (state) {
        case BV_CONNECTION_CONNECTED:
            return ConnectionState::CONNECTED;
        case BV_CONNECTION_INTERRUPTED:
            return ConnectionState::INTERRUPTED;
        case BV_CONNECTION_FAILED:
            break;
        }

        return ConnectionState::FAILED;
    }

    std::vector<BvVideoLayer> to_c(const std::vector<VideoLayer>& layers)
    {
        std::vector<BvVideoLayer> out;
        out.reserve(layers.size());

        for (const auto& layer : layers) {
            out.push_back({ layer.divisor, layer.kbps });
        }

        return out;
    }

    BvVideoOptions to_c(const VideoSettings& settings, const std::vector<BvVideoLayer>& layers)
    {
        return { settings.max_width, settings.max_height, settings.fps, settings.motion, layers.data(), layers.size() };
    }

    std::unique_ptr<VideoFrame> wrap(BvFrame* frame)
    {
        std::unique_ptr<BvFrame, decltype(&bv_frame_free)> owned { frame, &bv_frame_free };
        BvFramePlanes planes = bv_frame_planes(frame);

        auto wrapped = std::make_unique<VideoFrame>(
            frame, [](void* handle) { bv_frame_free(static_cast<BvFrame*>(handle)); },
            std::array<VideoFrame::Plane, 3> { { { planes.y, planes.stride_y }, { planes.u, planes.stride_u }, { planes.v, planes.stride_v } } },
            planes.width, planes.height, planes.rotation, planes.timestamp_us);

        static_cast<void>(owned.release());
        return wrapped;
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
            out.data = from_c(event.data.connection_state);
            return out;
        case BV_EVENT_REMOTE_TRACK_ADDED:
            out.data = TrackAdded { text(event.data.remote_track.track), text(event.data.remote_track.stream), event.data.remote_track.audio };
            return out;
        case BV_EVENT_REMOTE_TRACK_REMOVED:
            out.data = TrackRemoved { text(event.data.remote_track.track) };
            return out;
        case BV_EVENT_VIDEO_SIZE:
            out.data = VideoSize { text(event.data.video_size.track), event.data.video_size.width, event.data.video_size.height };
            return out;
        case BV_EVENT_AUDIO_DEVICES: {
            const auto& list = event.data.audio_devices;
            Devices devices { .request = list.request, .kind = from_c(list.kind), .names = { }, .current = std::nullopt };

            devices.names.reserve(list.count);

            for (std::size_t i = 0; i < list.count; ++i) {
                devices.names.push_back(text(list.names[i]));
            }

            if (list.current >= 0 && static_cast<std::size_t>(list.current) < devices.names.size()) {
                devices.current = devices.names[static_cast<std::size_t>(list.current)];
            }

            out.data = std::move(devices);
            return out;
        }
        case BV_EVENT_MICROPHONE_LEVEL:
            out.data = MicrophoneLevel { event.data.microphone_level.level_db, event.data.microphone_level.open };
            return out;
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

bool MediaEngine::hardware_encoding_supported() noexcept
{
    return bv_hardware_encoding_supported();
}

std::unique_ptr<MediaEngine> MediaEngine::create(Sink sink, FrameSink frames)
{
    auto impl = std::make_unique<Impl>();
    impl->sink = std::move(sink);
    impl->frames = std::move(frames);

    bv_set_log([](BvLogLevel level, const char* message) noexcept {
        try {
            if (level == BV_LOG_WARNING) {
                log_warning(message);
            } else {
                log_info(message);
            }
        } catch (...) {
            // Out of memory: the line is lost.
        }
    });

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
        [](void* user, const char* track, BvFrame* frame) noexcept {
            try {
                static_cast<Impl*>(user)->frames(view(track), wrap(frame));
            } catch (...) {
                // Out of memory: the frame is dropped.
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

void MediaEngine::open(std::uint64_t connection, const std::vector<IceServer>& servers, bool relay_only)
{
    std::vector<std::vector<const char*>> urls;
    std::vector<BvIceServer> ice;

    urls.reserve(servers.size());
    ice.reserve(servers.size());

    for (const auto& server : servers) {
        auto& list = urls.emplace_back();
        list.reserve(server.urls.size());

        for (const auto& url : server.urls) {
            list.push_back(url.c_str());
        }

        ice.push_back({ list.data(), list.size(), server.username.c_str(), server.credential.c_str() });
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

void MediaEngine::add_screen_audio(const std::string& track, std::uint32_t kbps)
{
    bv_add_screen_audio(impl_->engine, track.c_str(), kbps);
}

void MediaEngine::set_screen_audio_bitrate(const std::string& track, std::uint32_t kbps)
{
    bv_set_screen_audio_bitrate(impl_->engine, track.c_str(), kbps);
}

bool MediaEngine::push_screen_audio(const std::int16_t* samples)
{
    return bv_push_screen_audio(impl_->engine, samples);
}

void MediaEngine::add_video(VideoSource source, const std::string& track, const VideoSettings& settings)
{
    auto layers = to_c(settings.layers);
    BvVideoOptions options = to_c(settings, layers);
    bv_add_video(impl_->engine, to_c(source), track.c_str(), &options);
}

void MediaEngine::update_video(const std::string& track, const VideoSettings& settings)
{
    auto layers = to_c(settings.layers);
    BvVideoOptions options = to_c(settings, layers);
    bv_update_video(impl_->engine, track.c_str(), &options);
}

void MediaEngine::set_video_layers(const std::string& track, std::uint32_t active)
{
    bv_set_video_layers(impl_->engine, track.c_str(), active);
}

bool MediaEngine::push_frame(VideoSource source, const VideoFrameView& frame)
{
    BvFrameInput input {
        .format = to_c(frame.format),
        .width = frame.width,
        .height = frame.height,
        .planes = { frame.planes[0], frame.planes[1], frame.planes[2] },
        .strides = { frame.strides[0], frame.strides[1], frame.strides[2] },
        .rotation = frame.rotation,
        .timestamp_us = frame.timestamp_us,
    };

    return bv_push_frame(impl_->engine, to_c(source), &input);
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
    bv_set_noise_suppression(impl_->engine, to_c(suppression));
}

void MediaEngine::set_input_sensitivity(bool automatic, float threshold_db)
{
    bv_set_input_sensitivity(impl_->engine, automatic, threshold_db);
}

void MediaEngine::set_hardware_encoding(bool enabled)
{
    bv_set_hardware_encoding(impl_->engine, enabled);
}

void MediaEngine::set_microphone_check(MicrophoneCheck mode, std::uint64_t request)
{
    bv_set_microphone_check(impl_->engine, to_c(mode), request);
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
