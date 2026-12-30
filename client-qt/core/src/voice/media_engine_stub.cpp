// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

// Builds without the voice engine (BINGUSCHAT_BUILD_VOICE off): voice commands are refused before
// they reach an engine, so none of these is ever called.

#include "voice/media_engine.hpp"

namespace binguschat::core::detail::media {

struct MediaEngine::Impl { };

bool MediaEngine::supported() noexcept
{
    return false;
}

bool MediaEngine::hardware_encoding_supported() noexcept
{
    return false;
}

std::unique_ptr<MediaEngine> MediaEngine::create(Sink, FrameSink)
{
    return nullptr;
}

MediaEngine::MediaEngine(std::unique_ptr<Impl> impl)
    : impl_ { std::move(impl) }
{
}

MediaEngine::~MediaEngine() = default;

void MediaEngine::open(std::uint64_t, const std::vector<IceServer>&, bool) { }

void MediaEngine::close() { }

void MediaEngine::add_microphone(const std::string&) { }

void MediaEngine::add_screen_audio(const std::string&, std::uint32_t) { }

void MediaEngine::set_screen_audio_bitrate(const std::string&, std::uint32_t) { }

bool MediaEngine::push_screen_audio(const std::int16_t*)
{
    return false;
}

void MediaEngine::add_video(VideoSource, const std::string&, const VideoSettings&) { }

void MediaEngine::update_video(const std::string&, const VideoSettings&) { }

void MediaEngine::set_video_layers(const std::string&, std::uint32_t) { }

bool MediaEngine::push_frame(VideoSource, const VideoFrameView&)
{
    return false;
}

void MediaEngine::remove_track(const std::string&) { }

void MediaEngine::add_receivers(std::uint32_t, std::uint32_t) { }

void MediaEngine::create_offer() { }

void MediaEngine::set_answer(const std::string&) { }

void MediaEngine::add_candidate(const std::string&, std::int32_t, const std::string&) { }

void MediaEngine::set_track_volume(const std::string&, float) { }

void MediaEngine::set_muted(bool) { }

void MediaEngine::set_deafened(bool) { }

void MediaEngine::set_noise_suppression(NoiseSuppression) { }

void MediaEngine::set_input_sensitivity(bool, float) { }

void MediaEngine::set_hardware_encoding(bool) { }

void MediaEngine::set_microphone_check(MicrophoneCheck, std::uint64_t) { }

void MediaEngine::list_audio_devices(AudioKind, std::uint64_t) { }

void MediaEngine::select_audio_device(AudioKind, const std::string&, std::uint64_t) { }

} // namespace binguschat::core::detail::media
