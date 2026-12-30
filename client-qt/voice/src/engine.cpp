// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "engine.hpp"

#include "connection.hpp"
#include "video_codecs.hpp"

#include "api/audio/builtin_audio_processing_builder.h"
#include "api/audio_codecs/builtin_audio_decoder_factory.h"
#include "api/audio_codecs/builtin_audio_encoder_factory.h"
#include "api/create_modular_peer_connection_factory.h"
#include "api/enable_media.h"
#include "api/environment/environment_factory.h"
#include "api/field_trials_view.h"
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

    // Otherwise small video silently loses its largest simulcast layers.
    class FieldTrials final : public webrtc::FieldTrialsView {
    public:
        std::string Lookup(absl::string_view key) const override
        {
            return key == "WebRTC-LegacySimulcastLayerLimit" ? "Disabled" : "";
        }

        std::unique_ptr<webrtc::FieldTrialsView> CreateCopy() const override { return std::make_unique<FieldTrials>(); }
    };

} // namespace

std::unique_ptr<Engine> Engine::create(BvEventCallback callback, BvFrameCallback frames, void* user)
{
    std::unique_ptr<Engine> engine { new Engine(callback, frames, user) };

    return engine->start() ? std::move(engine) : nullptr;
}

Engine::Engine(BvEventCallback callback, BvFrameCallback frames, void* user)
    : callback_(callback)
    , frames_(frames)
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

    const webrtc::Environment env = webrtc::CreateEnvironment(std::make_unique<FieldTrials>());
    audio_ = create_audio_device(env, worker_.get());

    webrtc::AudioProcessing::Config config;
    config.pipeline.maximum_internal_processing_rate = 48000;
    webrtc::BuiltinAudioProcessingBuilder processing(config);
    processing.SetCapturePostProcessing(std::make_unique<CaptureProcessor>(capture_settings_, capture_level_));
    processing_ = processing.Build(env);

    if (!processing_) {
        return false;
    }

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
    dependencies.video_encoder_factory = create_video_encoder_factory();
    dependencies.video_decoder_factory = create_video_decoder_factory();
    dependencies.audio_processing_builder = webrtc::CustomAudioProcessing(processing_);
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
            stop_check();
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

    // A call needs its echo cancellation.
    if (check_ && check_->listening()) {
        set_microphone_check(BV_MICROPHONE_CHECK_METER, 0);
    }

    // Listening may work without it, and bv_add_microphone reports its absence.
    worker_->BlockingCall([this] { audio_->ensure(); });

    auto opened = std::make_unique<Connection>(*this, connection, ++serial_);

    if (opened->open(*factory_, configuration)) {
        connection_ = std::move(opened);
    }

    update_recording();
}

void Engine::close()
{
    connection_.reset();
    update_recording();
}

void Engine::add_microphone(const std::string& track)
{
    if (connection_ && ensure_audio(0)) {
        connection_->add_microphone(*factory_, track);
        update_recording();
    }
}

void Engine::add_video(BvVideoSource kind, const std::string& track, webrtc::scoped_refptr<VideoSource> source,
    const VideoOptions& options)
{
    if (connection_) {
        connection_->add_video(*factory_, kind, track, std::move(source), options);
    }
}

void Engine::add_screen_audio(
    const std::string& track, webrtc::scoped_refptr<ScreenAudioSource> source, uint32_t kbps)
{
    if (connection_) {
        connection_->add_screen_audio(*factory_, track, std::move(source), kbps);
    }
}

void Engine::set_microphone_check(BvMicrophoneCheck mode, uint64_t request)
{
    const bool listen = mode == BV_MICROPHONE_CHECK_LISTEN;

    if (mode != BV_MICROPHONE_CHECK_OFF && check_ && check_->listening() == listen) {
        return;
    }

    stop_check();

    if (mode != BV_MICROPHONE_CHECK_OFF) {
        start_check(listen, request);
    }

    update_recording();

    // libwebrtc was not let stop it for a muted call while the check held it.
    if (!check_ && connection_ && connection_->has_microphone() && muted_) {
        worker_->BlockingCall([this] { audio_->StopRecording(); });
    }
}

void Engine::start_check(bool listen, uint64_t request)
{
    if (listen && connection_) {
        emit_error(0, request, BV_ERROR_INVALID_ARGUMENT, "the microphone cannot be played back during a call");
        return;
    }

    if (!ensure_audio(request)) {
        return;
    }

    if (worker_->BlockingCall([this] { return audio_->list(BV_AUDIO_INPUT).names.empty(); })) {
        emit_error(0, request, BV_ERROR_DEVICE_FAILED, "there is no microphone");
        return;
    }

    worker_->BlockingCall([this] { audio_->limit_recording(true, true); });
    check_ = MicrophoneCheck::start(*this, *factory_, processing_, capture_level_, listen);

    if (!check_) {
        emit_error(0, request, BV_ERROR_DEVICE_FAILED, "could not start the microphone check");
    }
}

// Released first: closing the check is what stops the microphone nothing else uses.
void Engine::stop_check()
{
    worker_->BlockingCall([this] { audio_->limit_recording(false, false); });
    check_.reset();
}

void Engine::update_recording()
{
    const bool held = check_ != nullptr;
    const bool allowed = held || (!muted_ && connection_ && connection_->has_microphone());

    worker_->BlockingCall([this, allowed, held] { audio_->limit_recording(allowed, held); });
}

void Engine::remove_track(const std::string& track)
{
    if (connection_) {
        connection_->remove_track(track);
        update_recording();
    }
}

void Engine::set_muted(bool muted)
{
    muted_ = muted;
    update_recording();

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
using binguschat::voice::PushedTracks;
using binguschat::voice::ScreenAudioSource;
using binguschat::voice::video_options;
using binguschat::voice::VideoSource;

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

void reject(Engine& engine, const char* message)
{
    engine.post([&engine, message] { engine.emit_error(0, 0, BV_ERROR_INVALID_ARGUMENT, message); });
}

// The pushed tracks change at once, in the order of the commands, with the lock held.
void set_open(Engine& engine, bool open)
{
    PushedTracks& pushed = engine.pushed_tracks();
    pushed.open = open;
    pushed.screen_audio = { };

    for (PushedTracks::Video& video : pushed.videos) {
        video = { };
    }
}

void forget(PushedTracks& pushed, const std::string& track)
{
    if (pushed.screen_audio.track == track) {
        pushed.screen_audio = { };
    }

    for (PushedTracks::Video& video : pushed.videos) {
        if (video.track == track) {
            video = { };
        }
    }
}

uint32_t screen_audio_bitrate(uint32_t kbps)
{
    return std::clamp<uint32_t>(kbps, 6, 510);
}

} // namespace

extern "C" {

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
            server.urls.push_back(text(given.urls[url]));
        }

        configuration.servers.push_back(std::move(server));
    }

    Engine& engine = *handle->engine;
    std::lock_guard lock(engine.pushed_tracks().mutex);
    set_open(engine, true);
    engine.post([&engine, connection, configuration] { engine.open(connection, configuration); });
}

void bv_close(BvEngine* handle)
{
    Engine& engine = *handle->engine;
    std::lock_guard lock(engine.pushed_tracks().mutex);
    set_open(engine, false);
    engine.post([&engine] { engine.close(); });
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

    PushedTracks& pushed = engine.pushed_tracks();
    std::lock_guard lock(pushed.mutex);

    if (!pushed.open) {
        return;
    }

    auto source = webrtc::make_ref_counted<ScreenAudioSource>();
    forget(pushed, id);
    pushed.screen_audio = { id, source };

    engine.post([&engine, id, source, kbps = screen_audio_bitrate(kbps)] {
        engine.add_screen_audio(id, source, kbps);
    });
}

void bv_set_screen_audio_bitrate(BvEngine* handle, const char* track, uint32_t kbps)
{
    handle->engine->post_to_open([track = text(track), kbps = screen_audio_bitrate(kbps)](Connection& connection) {
        connection.set_screen_audio_bitrate(track, kbps);
    });
}

bool bv_push_screen_audio(BvEngine* handle, const int16_t* samples)
{
    if (!samples) {
        return false;
    }

    PushedTracks& pushed = handle->engine->pushed_tracks();
    webrtc::scoped_refptr<ScreenAudioSource> target;

    {
        std::lock_guard lock(pushed.mutex);
        target = pushed.screen_audio.source;
    }

    if (!target) {
        return false;
    }

    target->push(samples);

    return true;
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

    PushedTracks& pushed = engine.pushed_tracks();
    std::lock_guard lock(pushed.mutex);

    if (!pushed.open) {
        return;
    }

    auto frames = webrtc::make_ref_counted<VideoSource>(source == BV_VIDEO_SCREEN);
    frames->configure(*parsed);
    forget(pushed, id);
    pushed.videos[source] = { id, frames };

    engine.post([&engine, source, id, frames, options = std::move(*parsed)] {
        engine.add_video(source, id, frames, options);
    });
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
    if (!valid_source(source) || !frame) {
        return false;
    }

    PushedTracks& pushed = handle->engine->pushed_tracks();
    webrtc::scoped_refptr<VideoSource> target;

    {
        std::lock_guard lock(pushed.mutex);
        target = pushed.videos[source].source;
    }

    return target && target->push(*frame);
}

void bv_remove_track(BvEngine* handle, const char* track)
{
    Engine& engine = *handle->engine;
    std::string id = text(track);

    PushedTracks& pushed = engine.pushed_tracks();
    std::lock_guard lock(pushed.mutex);
    forget(pushed, id);
    engine.post([&engine, id] { engine.remove_track(id); });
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

void bv_set_microphone_check(BvEngine* handle, BvMicrophoneCheck mode, uint64_t request)
{
    Engine& engine = *handle->engine;

    engine.post([&engine, mode, request] {
        if (mode >= BV_MICROPHONE_CHECK_OFF && mode <= BV_MICROPHONE_CHECK_LISTEN) {
            engine.set_microphone_check(mode, request);
        } else {
            engine.emit_error(0, request, BV_ERROR_INVALID_ARGUMENT, "unknown microphone check");
        }
    });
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
