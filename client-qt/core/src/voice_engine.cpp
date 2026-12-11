// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "voice_engine.hpp"

#include "binguschat_voice.h"

#include <array>
#include <span>
#include <string_view>
#include <utility>

namespace binguschat::core::detail {

namespace {

    std::string text(const char* value)
    {
        return value == nullptr ? std::string { } : std::string { value };
    }

    BvAudioKind to_engine(AudioKind kind)
    {
        return kind == AudioKind::INPUT ? BV_AUDIO_INPUT : BV_AUDIO_OUTPUT;
    }

    std::string error_code(BvErrorCode code)
    {
        switch (code) {
        case BV_ERROR_CONNECT_FAILED:
            return "connect_failed";
        case BV_ERROR_PUBLISH_FAILED:
            return "publish_failed";
        case BV_ERROR_AUDIO_UNAVAILABLE:
            return "audio_unavailable";
        case BV_ERROR_DEVICE_NOT_FOUND:
            return "device_not_found";
        case BV_ERROR_DEVICE_FAILED:
            return "device_failed";
        case BV_ERROR_INVALID_ARGUMENT:
            return "invalid_argument";
        case BV_ERROR_SUBSCRIBE_FAILED:
            return "subscribe_failed";
        case BV_ERROR_PERMISSION_DENIED:
            return "missing_permission";
        }

        return "voice_error";
    }

    voice::Devices to_devices(const BvEvent& event)
    {
        const auto& list = event.data.audio_devices;
        voice::Devices devices {
            .request = list.request,
            .kind = list.kind == BV_AUDIO_INPUT ? AudioKind::INPUT : AudioKind::OUTPUT,
            .names = { },
            .current = std::nullopt,
        };

        for (const BvAudioDevice& device : std::span { list.devices, list.count }) {
            devices.names.push_back(text(device.name));

            if (device.index == list.current) {
                devices.current = devices.names.back();
            }
        }

        return devices;
    }

    std::optional<VideoSource> video_source(BvTrackSource source)
    {
        switch (source) {
        case BV_SOURCE_CAMERA:
            return VideoSource::CAMERA;
        case BV_SOURCE_SCREEN:
            return VideoSource::SCREEN;
        default:
            return std::nullopt;
        }
    }

    BvTrackSource to_engine(VideoSource source)
    {
        return source == VideoSource::CAMERA ? BV_SOURCE_CAMERA : BV_SOURCE_SCREEN;
    }

    BvVideoQuality to_engine(VideoQuality quality)
    {
        switch (quality) {
        case VideoQuality::LOW:
            return BV_VIDEO_LOW;
        case VideoQuality::MEDIUM:
            return BV_VIDEO_MEDIUM;
        case VideoQuality::HIGH:
            return BV_VIDEO_HIGH;
        }

        return BV_VIDEO_LOW;
    }

    BvPixelFormat to_engine(PixelFormat format)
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
            return BV_PIXEL_RGBA;
        }

        return BV_PIXEL_I420;
    }

    // Participants are not used. Only video tracks are.
    std::optional<VoiceEngineEvent> translate_track(const BvEvent& event)
    {
        const auto& track = event.data.track;
        auto source = video_source(track.source);

        if (!source) {
            return std::nullopt;
        }

        std::string identity = text(track.identity);

        switch (event.kind) {
        case BV_EVENT_TRACK_PUBLISHED:
            return voice::TrackPublished { std::move(identity), *source, track.muted, track.width, track.height };
        case BV_EVENT_TRACK_UNPUBLISHED:
            return voice::TrackUnpublished { std::move(identity), *source };
        case BV_EVENT_TRACK_MUTED:
            return voice::TrackMuted { std::move(identity), *source, track.muted };
        default:
            return voice::TrackResized { std::move(identity), *source, track.width, track.height };
        }
    }

    std::optional<VoiceEngineEvent> translate(const BvEvent& event)
    {
        switch (event.kind) {
        case BV_EVENT_CONNECTED:
            return voice::Connected { };
        case BV_EVENT_DISCONNECTED:
            return voice::Disconnected { text(event.data.disconnected.reason) };
        case BV_EVENT_RECONNECTING:
            return voice::Reconnecting { };
        case BV_EVENT_RECONNECTED:
            return voice::Reconnected { };
        case BV_EVENT_ACTIVE_SPEAKERS: {
            voice::Speakers speakers;
            const auto& list = event.data.active_speakers;

            for (const char* identity : std::span { list.identities, list.count }) {
                speakers.identities.push_back(text(identity));
            }

            return speakers;
        }
        case BV_EVENT_LOCAL_AUDIO_LEVEL:
            return voice::Level { event.data.local_audio_level.level };
        case BV_EVENT_AUDIO_DEVICES:
            return to_devices(event);
        case BV_EVENT_ERROR:
            return voice::Error { event.data.error.request, error_code(event.data.error.code), text(event.data.error.message),
                video_source(event.data.error.source), event.data.error.source == BV_SOURCE_SCREEN_AUDIO };
        case BV_EVENT_SHAREABLE_APPS: {
            voice::ShareableApps apps;
            const auto& list = event.data.shareable_apps;

            for (const BvApp& app : std::span { list.apps, list.count }) {
                apps.apps.push_back(ShareableApp { text(app.key), text(app.name), text(app.icon) });
            }

            return apps;
        }
        case BV_EVENT_MICROPHONE_LEVEL:
            return voice::MicrophoneLevel { event.data.microphone_level.level_db, event.data.microphone_level.open };
        case BV_EVENT_TRACK_PUBLISHED:
        case BV_EVENT_TRACK_UNPUBLISHED:
        case BV_EVENT_TRACK_MUTED:
        case BV_EVENT_TRACK_RESIZED:
            return translate_track(event);
        default:
            return std::nullopt;
        }
    }

    struct Sinks {
        VoiceEngine::Sink events;
        VoiceEngine::VideoSink video;
    };

    // On an engine thread, which cannot be unwound through: an exception here ends the process.
    void on_event(void* user, const BvEvent* event) noexcept
    {
        auto& sinks = *static_cast<Sinks*>(user);

        if (auto translated = translate(*event)) {
            sinks.events(std::move(*translated));
        }
    }

    void release_frame(void* handle)
    {
        bv_video_frame_free(static_cast<BvVideoFrame*>(handle));
    }

    void on_video(void* user, const char* identity, BvTrackSource source, BvVideoFrame* frame) noexcept
    {
        auto& sinks = *static_cast<Sinks*>(user);
        auto video = video_source(source);

        if (!video) {
            bv_video_frame_free(frame);
            return;
        }

        BvI420 i420 = bv_video_frame_i420(frame);
        std::array<VideoFrame::Plane, 3> planes { {
            { i420.y, i420.stride_y },
            { i420.u, i420.stride_u },
            { i420.v, i420.stride_v },
        } };

        sinks.video(identity == nullptr ? std::string_view { } : std::string_view { identity }, *video,
            std::make_unique<VideoFrame>(frame, &release_frame, planes, i420.width, i420.height, i420.rotation, i420.timestamp_us));
    }

} // namespace

struct VoiceEngine::Impl {
    Sinks sinks;
    BvEngine* engine = nullptr;
};

bool VoiceEngine::supported() noexcept
{
    return true;
}

std::unique_ptr<VoiceEngine> VoiceEngine::create(Sink sink, VideoSink video)
{
    auto impl = std::make_unique<Impl>();
    impl->sinks = Sinks { std::move(sink), std::move(video) };
    impl->engine = bv_engine_new(&on_event, &on_video, &impl->sinks);

    if (impl->engine == nullptr) {
        return nullptr;
    }

    return std::unique_ptr<VoiceEngine> { new VoiceEngine { std::move(impl) } };
}

VoiceEngine::VoiceEngine(std::unique_ptr<Impl> impl)
    : impl_ { std::move(impl) }
{
}

VoiceEngine::~VoiceEngine()
{
    // Joins the engine's threads: no callback runs after it returns, so the sinks may go.
    bv_engine_free(impl_->engine);
}

void VoiceEngine::connect(const std::string& url, const std::string& token)
{
    bv_connect(impl_->engine, url.c_str(), token.c_str());
}

void VoiceEngine::disconnect()
{
    bv_disconnect(impl_->engine);
}

void VoiceEngine::set_muted(bool muted)
{
    bv_set_microphone_muted(impl_->engine, muted);
}

void VoiceEngine::set_deafened(bool deafened)
{
    bv_set_deafened(impl_->engine, deafened);
}

void VoiceEngine::list_devices(AudioKind kind, std::uint64_t request)
{
    bv_audio_devices(impl_->engine, to_engine(kind), request);
}

void VoiceEngine::select_device(AudioKind kind, const std::string& name, std::uint64_t request)
{
    bv_select_audio_device(impl_->engine, to_engine(kind), name.c_str(), request);
}

void VoiceEngine::set_camera(bool enabled, std::uint32_t width, std::uint32_t height, std::uint32_t fps)
{
    BvCameraOptions options { .width = width, .height = height, .fps = fps };
    bv_set_camera(impl_->engine, enabled, &options);
}

void VoiceEngine::set_screen(bool enabled, std::uint32_t max_height, std::uint32_t fps, std::uint32_t kbps, bool motion)
{
    BvScreenOptions options { .max_height = max_height, .fps = fps, .kbps = kbps, .motion = motion };
    bv_set_screen(impl_->engine, enabled, &options);
}

void VoiceEngine::set_screen_audio(bool enabled, bool all_apps, const std::vector<std::string>& apps, std::uint32_t kbps)
{
    std::vector<const char*> keys;

    for (const std::string& app : apps) {
        keys.push_back(app.c_str());
    }

    BvScreenAudioOptions options { .all = all_apps, .apps = keys.data(), .count = keys.size(), .kbps = kbps };
    bv_set_screen_audio(impl_->engine, enabled, &options);
}

void VoiceEngine::watch_shareable_apps(bool watching)
{
    bv_watch_shareable_apps(impl_->engine, watching);
}

void VoiceEngine::set_noise_suppression(NoiseSuppression suppression)
{
    switch (suppression) {
    case NoiseSuppression::OFF:
        bv_set_noise_suppression(impl_->engine, BV_NOISE_SUPPRESSION_OFF);
        return;
    case NoiseSuppression::LOW:
        bv_set_noise_suppression(impl_->engine, BV_NOISE_SUPPRESSION_LOW);
        return;
    case NoiseSuppression::HIGH:
        bv_set_noise_suppression(impl_->engine, BV_NOISE_SUPPRESSION_HIGH);
        return;
    }
}

void VoiceEngine::set_input_sensitivity(bool automatic, float threshold_db)
{
    bv_set_input_sensitivity(impl_->engine, automatic, threshold_db);
}

void VoiceEngine::set_microphone_check(MicrophoneCheck mode, std::uint64_t request)
{
    switch (mode) {
    case MicrophoneCheck::OFF:
        bv_set_microphone_check(impl_->engine, BV_MICROPHONE_CHECK_OFF, request);
        return;
    case MicrophoneCheck::METER:
        bv_set_microphone_check(impl_->engine, BV_MICROPHONE_CHECK_METER, request);
        return;
    case MicrophoneCheck::LISTEN:
        bv_set_microphone_check(impl_->engine, BV_MICROPHONE_CHECK_LISTEN, request);
        return;
    }
}

void VoiceEngine::watch(const std::string& identity, VideoSource source, VideoQuality quality)
{
    bv_watch_video(impl_->engine, identity.c_str(), to_engine(source), to_engine(quality));
}

void VoiceEngine::unwatch(const std::string& identity, VideoSource source)
{
    bv_unwatch_video(impl_->engine, identity.c_str(), to_engine(source));
}

void VoiceEngine::set_screen_volume(const std::string& identity, float volume)
{
    bv_set_screen_volume(impl_->engine, identity.c_str(), volume);
}

void VoiceEngine::set_member_volume(const std::string& identity, float volume)
{
    bv_set_member_volume(impl_->engine, identity.c_str(), volume);
}

bool VoiceEngine::push_frame(VideoSource source, const VideoFrameView& frame)
{
    BvFrameInput input {
        .format = to_engine(frame.format),
        .width = frame.width,
        .height = frame.height,
        .planes = { frame.planes[0], frame.planes[1], frame.planes[2] },
        .strides = { frame.strides[0], frame.strides[1], frame.strides[2] },
        .rotation = frame.rotation,
        .timestamp_us = frame.timestamp_us,
    };

    return source == VideoSource::SCREEN ? bv_push_screen_frame(impl_->engine, &input) : bv_push_camera_frame(impl_->engine, &input);
}

} // namespace binguschat::core::detail
