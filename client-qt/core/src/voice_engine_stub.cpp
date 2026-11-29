// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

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

void VoiceEngine::set_echo_cancellation(bool) { }

void VoiceEngine::set_noise_suppression(bool) { }

void VoiceEngine::set_auto_gain(bool) { }

} // namespace binguschat::core::detail
