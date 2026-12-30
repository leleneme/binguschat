// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "binguschat_voice.h"

#include "connection.hpp"
#include "engine.hpp"
#include "log.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

using binguschat::voice::Connection;
using binguschat::voice::Engine;
using binguschat::voice::video_options;

struct BvEngine {
    std::unique_ptr<Engine> engine;
};

namespace {

std::string text(const char* value)
{
    return value ? value : "";
}

bool valid_kind(BvAudioKind kind)
{
    return kind == BV_AUDIO_INPUT || kind == BV_AUDIO_OUTPUT;
}

bool valid_source(BvVideoSource source)
{
    return source == BV_VIDEO_CAMERA || source == BV_VIDEO_SCREEN;
}

void reject(Engine& engine, const char* message, uint64_t request = 0)
{
    engine.post([&engine, message, request] { engine.emit_error(0, request, BV_ERROR_INVALID_ARGUMENT, message); });
}

uint32_t screen_audio_bitrate(uint32_t kbps)
{
    return std::clamp<uint32_t>(kbps, 6, 510);
}

} // namespace

extern "C" {

void bv_set_log(BvLogCallback callback)
{
    binguschat::voice::set_log(callback);
}

bool bv_hardware_encoding_supported()
{
#ifdef BINGUSCHAT_HARDWARE_VIDEO
    return true;
#else
    return false;
#endif
}

BvEngine* bv_engine_new(BvEventCallback callback, BvFrameCallback frames, void* user)
{
    if (!callback || !frames) {
        return nullptr;
    }

    auto engine = Engine::create(callback, frames, user);

    return engine ? new BvEngine { std::move(engine) } : nullptr;
}

void bv_engine_free(BvEngine* engine)
{
    delete engine;
}

void bv_open(BvEngine* handle, uint64_t connection, const BvConnectionOptions* options)
{
    webrtc::PeerConnectionInterface::RTCConfiguration configuration;
    configuration.sdp_semantics = webrtc::SdpSemantics::kUnifiedPlan;
    configuration.bundle_policy = webrtc::PeerConnectionInterface::kBundlePolicyMaxBundle;
    configuration.rtcp_mux_policy = webrtc::PeerConnectionInterface::kRtcpMuxPolicyRequire;
    configuration.continual_gathering_policy = webrtc::PeerConnectionInterface::GATHER_CONTINUALLY;

    if (options && options->relay_only) {
        configuration.type = webrtc::PeerConnectionInterface::kRelay;
    }

    for (size_t i = 0; options && i < options->ice_server_count; ++i) {
        const BvIceServer& given = options->ice_servers[i];
        webrtc::PeerConnectionInterface::IceServer server;
        server.username = text(given.username);
        server.password = text(given.credential);

        for (size_t url = 0; url < given.url_count; ++url) {
            server.urls.emplace_back(text(given.urls[url]));
        }

        configuration.servers.push_back(std::move(server));
    }

    handle->engine->open(connection, std::move(configuration));
}

void bv_close(BvEngine* handle)
{
    handle->engine->close();
}

void bv_add_microphone(BvEngine* handle, const char* track)
{
    Engine& engine = *handle->engine;
    engine.post([&engine, track = text(track)] { engine.add_microphone(track); });
}

void bv_add_screen_audio(BvEngine* handle, const char* track, uint32_t kbps)
{
    Engine& engine = *handle->engine;
    std::string id = text(track);

    if (id.empty()) {
        reject(engine, "invalid screen audio track");
        return;
    }

    engine.add_screen_audio(std::move(id), screen_audio_bitrate(kbps));
}

void bv_set_screen_audio_bitrate(BvEngine* handle, const char* track, uint32_t kbps)
{
    handle->engine->post_to_open([track = text(track), kbps = screen_audio_bitrate(kbps)](Connection& connection) {
        connection.set_screen_audio_bitrate(track, kbps);
    });
}

bool bv_push_screen_audio(BvEngine* handle, const int16_t* samples)
{
    return samples && handle->engine->push_screen_audio(samples);
}

void bv_add_video(BvEngine* handle, BvVideoSource source, const char* track, const BvVideoOptions* options)
{
    Engine& engine = *handle->engine;
    auto parsed = video_options(options);
    std::string id = text(track);

    if (!valid_source(source) || !parsed || id.empty()) {
        reject(engine, "invalid video source, track or options");
        return;
    }

    engine.add_video(source, std::move(id), std::move(*parsed));
}

void bv_update_video(BvEngine* handle, const char* track, const BvVideoOptions* options)
{
    auto parsed = video_options(options);

    if (!parsed) {
        reject(*handle->engine, "invalid video options");
        return;
    }

    handle->engine->post_to_open([track = text(track), options = std::move(*parsed)](Connection& connection) {
        connection.update_video(track, options);
    });
}

void bv_set_video_layers(BvEngine* handle, const char* track, uint32_t active)
{
    handle->engine->post_to_open([track = text(track), active](Connection& connection) {
        connection.set_video_layers(track, active);
    });
}

bool bv_push_frame(BvEngine* handle, BvVideoSource source, const BvFrameInput* frame)
{
    return valid_source(source) && frame && handle->engine->push_video(source, *frame);
}

void bv_remove_track(BvEngine* handle, const char* track)
{
    handle->engine->remove_track(text(track));
}

void bv_add_receivers(BvEngine* handle, uint32_t audio, uint32_t video)
{
    handle->engine->post_to_open([audio, video](Connection& connection) { connection.add_receivers(audio, video); });
}

void bv_create_offer(BvEngine* handle)
{
    handle->engine->post_to_open([](Connection& connection) { connection.create_offer(); });
}

void bv_set_answer(BvEngine* handle, const char* sdp)
{
    handle->engine->post_to_open([sdp = text(sdp)](Connection& connection) { connection.set_answer(sdp); });
}

void bv_add_candidate(BvEngine* handle, const char* mid, int32_t line, const char* candidate)
{
    handle->engine->post_to_open([mid = text(mid), line, candidate = text(candidate)](Connection& connection) {
        connection.add_candidate(mid, line, candidate);
    });
}

void bv_set_track_volume(BvEngine* handle, const char* track, float volume)
{
    if (std::isnan(volume)) {
        return;
    }

    handle->engine->post_to_open([track = text(track), volume](Connection& connection) {
        connection.set_volume(track, std::clamp(volume, 0.0F, 2.0F));
    });
}

void bv_set_muted(BvEngine* handle, bool muted)
{
    Engine& engine = *handle->engine;
    engine.post([&engine, muted] { engine.set_muted(muted); });
}

void bv_set_deafened(BvEngine* handle, bool deafened)
{
    Engine& engine = *handle->engine;
    engine.post([&engine, deafened] { engine.set_deafened(deafened); });
}

void bv_set_noise_suppression(BvEngine* handle, BvNoiseSuppression suppression)
{
    if (suppression >= BV_NOISE_SUPPRESSION_OFF && suppression <= BV_NOISE_SUPPRESSION_HIGH) {
        handle->engine->capture_settings().suppression.store(suppression, std::memory_order_relaxed);
    }
}

void bv_set_input_sensitivity(BvEngine* handle, bool automatic, float threshold_db)
{
    auto& settings = handle->engine->capture_settings();
    const float threshold = std::isnan(threshold_db) ? -100.0F : std::clamp(threshold_db, -100.0F, 0.0F);

    settings.automatic.store(automatic, std::memory_order_relaxed);
    settings.threshold_db.store(threshold, std::memory_order_relaxed);
}

void bv_set_hardware_encoding(BvEngine* handle, bool enabled)
{
    handle->engine->hardware_encoding().store(enabled, std::memory_order_relaxed);
}

void bv_set_microphone_check(BvEngine* handle, BvMicrophoneCheck mode, uint64_t request)
{
    Engine& engine = *handle->engine;

    if (mode < BV_MICROPHONE_CHECK_OFF || mode > BV_MICROPHONE_CHECK_LISTEN) {
        reject(engine, "unknown microphone check", request);
        return;
    }

    engine.post([&engine, mode, request] { engine.set_microphone_check(mode, request); });
}

void bv_list_audio_devices(BvEngine* handle, BvAudioKind kind, uint64_t request)
{
    Engine& engine = *handle->engine;

    if (!valid_kind(kind)) {
        reject(engine, "unknown audio device kind", request);
        return;
    }

    engine.post([&engine, kind, request] { engine.list_devices(kind, request); });
}

void bv_select_audio_device(BvEngine* handle, BvAudioKind kind, const char* name, uint64_t request)
{
    Engine& engine = *handle->engine;
    std::string device = text(name);

    if (!valid_kind(kind) || device.empty()) {
        reject(engine, "unknown audio device kind or empty name", request);
        return;
    }

    engine.post([&engine, kind, device = std::move(device), request] { engine.select_device(kind, device, request); });
}

} // extern "C"
