// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "voice_engine.hpp"

#include "binguschat_voice.h"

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

        for (std::size_t index = 0; index < list.count; ++index) {
            const BvAudioDevice& device = list.devices[index];
            devices.names.push_back(text(device.name));

            if (device.index == list.current) {
                devices.current = devices.names.back();
            }
        }

        return devices;
    }

    // Participants and tracks are not used yet.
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

            for (std::size_t index = 0; index < list.count; ++index) {
                speakers.identities.push_back(text(list.identities[index]));
            }

            return speakers;
        }
        case BV_EVENT_LOCAL_AUDIO_LEVEL:
            return voice::Level { event.data.local_audio_level.level };
        case BV_EVENT_AUDIO_DEVICES:
            return to_devices(event);
        case BV_EVENT_ERROR:
            return voice::Error { event.data.error.request, error_code(event.data.error.code), text(event.data.error.message) };
        default:
            return std::nullopt;
        }
    }

    // On an engine thread, which cannot be unwound through: an exception here ends the process.
    void on_event(void* user, const BvEvent* event) noexcept
    {
        auto& sink = *static_cast<VoiceEngine::Sink*>(user);

        if (auto translated = translate(*event)) {
            sink(std::move(*translated));
        }
    }

} // namespace

struct VoiceEngine::Impl {
    Sink sink;
    BvEngine* engine = nullptr;
};

bool VoiceEngine::supported() noexcept
{
    return true;
}

std::unique_ptr<VoiceEngine> VoiceEngine::create(Sink sink)
{
    auto impl = std::make_unique<Impl>();
    impl->sink = std::move(sink);
    impl->engine = bv_engine_new(&on_event, &impl->sink);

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
    // Joins the engine's threads: no callback runs after it returns, so the sink may go.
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

void VoiceEngine::set_echo_cancellation(bool enabled)
{
    bv_set_echo_cancellation(impl_->engine, enabled);
}

void VoiceEngine::set_noise_suppression(bool enabled)
{
    bv_set_noise_suppression(impl_->engine, enabled);
}

void VoiceEngine::set_auto_gain(bool enabled)
{
    bv_set_auto_gain_control(impl_->engine, enabled);
}

} // namespace binguschat::core::detail
