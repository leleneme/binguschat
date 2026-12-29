// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "engine.hpp"

#include "connection.hpp"

#include "api/audio/builtin_audio_processing_builder.h"
#include "api/audio_codecs/builtin_audio_decoder_factory.h"
#include "api/audio_codecs/builtin_audio_encoder_factory.h"
#include "api/create_modular_peer_connection_factory.h"
#include "api/enable_media.h"
#include "api/environment/environment_factory.h"
#include "api/make_ref_counted.h"
#include "api/rtc_event_log/rtc_event_log_factory.h"
#include "rtc_base/logging.h"
#include "rtc_base/ssl_adapter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <utility>
#include <vector>

namespace binguschat::voice {

namespace {

    class StderrLog final : public webrtc::LogSink {
    public:
        void OnLogMessage(const std::string& message) override
        {
            // Unparseable SDP lines and ICE candidates are quoted with their credentials; the rest
            // is noise from every negotiation with our edits or LiveKit's answers.
            for (std::string_view unwanted : { "Failed to parse", "Cand[", "sdp_munging_detector", "codec collision" }) {
                if (message.find(unwanted) != std::string::npos) {
                    return;
                }
            }

            std::fputs(message.c_str(), stderr);
        }
    };

    void start_libwebrtc()
    {
        static std::once_flag once;

        std::call_once(once, [] {
            static StderrLog log;

            webrtc::LogMessage::SetLogToStderr(false);
            webrtc::LogMessage::LogToDebug(webrtc::LS_NONE);
            webrtc::LogMessage::AddLogToStream(&log, webrtc::LS_WARNING);
            webrtc::InitializeSSL();
        });
    }

    std::unique_ptr<webrtc::Thread> start_thread(std::unique_ptr<webrtc::Thread> thread, const char* name)
    {
        thread->SetName(name, nullptr);

        return thread->Start() ? std::move(thread) : nullptr;
    }

} // namespace

std::unique_ptr<Engine> Engine::create(BvEventCallback callback, void* user)
{
    std::unique_ptr<Engine> engine { new Engine(callback, user) };

    return engine->start() ? std::move(engine) : nullptr;
}

Engine::Engine(BvEventCallback callback, void* user)
    : callback_(callback)
    , user_(user)
{
}

bool Engine::start()
{
    start_libwebrtc();

    network_ = start_thread(webrtc::Thread::CreateWithSocketServer(), "bv-network");
    worker_ = start_thread(webrtc::Thread::Create(), "bv-worker");
    signaling_ = start_thread(webrtc::Thread::Create(), "bv-signaling");
    thread_ = start_thread(webrtc::Thread::Create(), "bv-engine");

    if (!network_ || !worker_ || !signaling_ || !thread_) {
        return false;
    }

    const webrtc::Environment env = webrtc::CreateEnvironment();
    audio_ = create_audio_device(env, worker_.get());

    webrtc::AudioProcessing::Config config;
    config.pipeline.maximum_internal_processing_rate = 48000;
    auto processing = std::make_unique<webrtc::BuiltinAudioProcessingBuilder>(config);
    processing->SetCapturePostProcessing(std::make_unique<CaptureProcessor>(capture_settings_));

    webrtc::PeerConnectionFactoryDependencies dependencies;
    dependencies.network_thread = network_.get();
    dependencies.worker_thread = worker_.get();
    dependencies.signaling_thread = signaling_.get();
    dependencies.socket_factory = network_->socketserver();
    dependencies.event_log_factory = std::make_unique<webrtc::RtcEventLogFactory>();
    dependencies.env = env;
    dependencies.adm = audio_;
    dependencies.audio_encoder_factory = webrtc::CreateBuiltinAudioEncoderFactory();
    dependencies.audio_decoder_factory = webrtc::CreateBuiltinAudioDecoderFactory();
    dependencies.audio_processing_builder = std::move(processing);
    webrtc::EnableMedia(dependencies);

    factory_ = webrtc::CreateModularPeerConnectionFactory(std::move(dependencies));

    if (!factory_) {
        return false;
    }

    // Before any connection: one that opens without a device in place may stay silent.
    post([this] { worker_->BlockingCall([this] { audio_->ensure(); }); });

    return true;
}

Engine::~Engine()
{
    if (thread_) {
        thread_->BlockingCall([this] {
            connection_.reset();
            factory_ = nullptr;
        });
    }

    if (worker_) {
        worker_->BlockingCall([this] { audio_ = nullptr; });
    }

    // The engine thread first: what the others still post to it is dropped, so no callback follows.
    for (auto* thread : { &thread_, &signaling_, &worker_, &network_ }) {
        if (*thread) {
            (*thread)->Stop();
        }
    }
}

void Engine::post(Task task)
{
    thread_->PostTask(std::move(task));
}

void Engine::post_to_open(ConnectionTask task)
{
    post([this, task = std::move(task)]() mutable {
        if (connection_) {
            std::move(task)(*connection_);
        }
    });
}

void Engine::post_to(uint64_t serial, ConnectionTask task)
{
    post([this, serial, task = std::move(task)]() mutable {
        if (connection_ && connection_->serial() == serial) {
            std::move(task)(*connection_);
        }
    });
}

void Engine::emit(const BvEvent& event)
{
    callback_(user_, &event);
}

void Engine::emit_error(uint64_t connection, uint64_t request, BvErrorCode code, const std::string& message)
{
    BvEvent event { };
    event.kind = BV_EVENT_ERROR;
    event.connection = connection;
    event.data.error = { request, code, message.c_str() };
    emit(event);
}

bool Engine::ensure_audio(uint64_t request)
{
    const bool ready = worker_->BlockingCall([this] { return audio_->ensure(); });

    if (!ready) {
        const uint64_t connection = request == 0 && connection_ ? connection_->id() : 0;
        emit_error(connection, request, BV_ERROR_AUDIO_UNAVAILABLE, "no audio system");
    }

    return ready;
}

void Engine::open(uint64_t connection, const webrtc::PeerConnectionInterface::RTCConfiguration& configuration)
{
    connection_.reset();

    // Listening may work without it, and bv_add_microphone reports its absence.
    worker_->BlockingCall([this] { audio_->ensure(); });

    auto opened = std::make_unique<Connection>(*this, connection, ++serial_);

    if (opened->open(*factory_, configuration)) {
        connection_ = std::move(opened);
    }
}

void Engine::close()
{
    connection_.reset();
}

void Engine::add_microphone(const std::string& track)
{
    if (connection_ && ensure_audio(0)) {
        connection_->add_microphone(*factory_, track);
    }
}

void Engine::set_muted(bool muted)
{
    muted_ = muted;

    if (connection_) {
        connection_->apply_muted();
    }
}

void Engine::set_deafened(bool deafened)
{
    deafened_.store(deafened);

    if (connection_) {
        connection_->apply_playback();
    }
}

void Engine::list_devices(BvAudioKind kind, uint64_t request)
{
    if (!ensure_audio(request)) {
        return;
    }

    const DeviceList list = worker_->BlockingCall([this, kind] { return audio_->list(kind); });

    std::vector<const char*> names;
    names.reserve(list.names.size());

    for (const std::string& name : list.names) {
        names.push_back(name.c_str());
    }

    BvEvent event { };
    event.kind = BV_EVENT_AUDIO_DEVICES;
    event.data.audio_devices = { request, kind, names.data(), names.size(), list.current };
    emit(event);
}

void Engine::select_device(BvAudioKind kind, const std::string& name, uint64_t request)
{
    if (!ensure_audio(request)) {
        return;
    }

    switch (worker_->BlockingCall([&] { return audio_->select(kind, name); })) {
    case Selection::done:
        list_devices(kind, request);
        break;
    case Selection::not_found:
        emit_error(0, request, BV_ERROR_DEVICE_NOT_FOUND, "no audio device named " + name);
        break;
    case Selection::failed:
        emit_error(0, request, BV_ERROR_DEVICE_FAILED, "could not switch to " + name);
        break;
    }
}

} // namespace binguschat::voice

using binguschat::voice::Connection;
using binguschat::voice::Engine;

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

} // namespace

extern "C" {

BvEngine* bv_engine_new(BvEventCallback callback, void* user)
{
    if (!callback) {
        return nullptr;
    }

    auto engine = Engine::create(callback, user);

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
            server.urls.push_back(text(given.urls[url]));
        }

        configuration.servers.push_back(std::move(server));
    }

    Engine& engine = *handle->engine;
    engine.post([&engine, connection, configuration] { engine.open(connection, configuration); });
}

void bv_close(BvEngine* handle)
{
    Engine& engine = *handle->engine;
    engine.post([&engine] { engine.close(); });
}

void bv_add_microphone(BvEngine* handle, const char* track)
{
    Engine& engine = *handle->engine;
    engine.post([&engine, track = text(track)] { engine.add_microphone(track); });
}

void bv_remove_track(BvEngine* handle, const char* track)
{
    handle->engine->post_to_open([track = text(track)](Connection& connection) { connection.remove_track(track); });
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

void bv_list_audio_devices(BvEngine* handle, BvAudioKind kind, uint64_t request)
{
    Engine& engine = *handle->engine;

    engine.post([&engine, kind, request] {
        if (valid_kind(kind)) {
            engine.list_devices(kind, request);
        } else {
            engine.emit_error(0, request, BV_ERROR_INVALID_ARGUMENT, "unknown audio device kind");
        }
    });
}

void bv_select_audio_device(BvEngine* handle, BvAudioKind kind, const char* name, uint64_t request)
{
    Engine& engine = *handle->engine;

    engine.post([&engine, kind, name = text(name), request] {
        if (valid_kind(kind) && !name.empty()) {
            engine.select_device(kind, name, request);
        } else {
            engine.emit_error(0, request, BV_ERROR_INVALID_ARGUMENT, "unknown audio device kind or empty name");
        }
    });
}

} // extern "C"
