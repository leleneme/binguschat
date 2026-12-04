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

std::unique_ptr<VoiceEngine> VoiceEngine::create(Sink)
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

} // namespace binguschat::core::detail
