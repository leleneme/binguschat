// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

// Builds without the voice engine (BINGUSCHAT_BUILD_VOICE off): voice commands are refused before
// they reach an engine, so none of these is ever called.

#include "voice_engine.hpp"

namespace binguschat::core::detail {

struct VoiceEngine::Impl { };

bool VoiceEngine::supported() noexcept
{
    return false;
}

std::unique_ptr<VoiceEngine> VoiceEngine::create(Sink, VideoSink)
{
    return nullptr;
}

VoiceEngine::VoiceEngine(std::unique_ptr<Impl> impl)
    : impl_ { std::move(impl) }
{
}

VoiceEngine::~VoiceEngine() = default;

void VoiceEngine::connect(const std::string&, const std::string&) { }

void VoiceEngine::disconnect() { }

void VoiceEngine::set_muted(bool) { }

void VoiceEngine::set_deafened(bool) { }

void VoiceEngine::list_devices(AudioKind, std::uint64_t) { }

void VoiceEngine::select_device(AudioKind, const std::string&, std::uint64_t) { }

void VoiceEngine::set_camera(bool, std::uint32_t, std::uint32_t, std::uint32_t) { }

void VoiceEngine::set_screen(bool, std::uint32_t, std::uint32_t, std::uint32_t, bool) { }

void VoiceEngine::set_screen_audio(bool, bool, const std::vector<std::string>&, std::uint32_t) { }

void VoiceEngine::watch_shareable_apps(bool) { }

void VoiceEngine::set_noise_suppression(NoiseSuppression) { }

void VoiceEngine::set_input_sensitivity(bool, float) { }

void VoiceEngine::set_microphone_check(MicrophoneCheck, std::uint64_t) { }

void VoiceEngine::watch(const std::string&, VideoSource, VideoQuality) { }

void VoiceEngine::unwatch(const std::string&, VideoSource) { }

void VoiceEngine::set_screen_volume(const std::string&, float) { }

void VoiceEngine::set_member_volume(const std::string&, float) { }

bool VoiceEngine::push_frame(VideoSource, const VideoFrameView&)
{
    return false;
}

} // namespace binguschat::core::detail
