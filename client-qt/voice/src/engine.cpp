// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "engine.hpp"

#include "connection.hpp"
#include "log.hpp"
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

#ifdef WEBRTC_WIN
#include "rtc_base/win32_socket_init.h"
#endif

#include <mutex>
#include <string_view>
#include <utility>
#include <vector>

namespace binguschat::voice {

namespace {

    class LibwebrtcLog final : public webrtc::LogSink {
    public:
        void OnLogMessage(const std::string& message) override
        {
            // Unparseable SDP lines and ICE candidates are quoted with their credentials; the rest
            // is noise from every negotiation with our edits or LiveKit's answers. The encoder fallback warns
            // for every camera layer, which is encoded in software by design.
            for (std::string_view unwanted : { "Failed to parse", "Cand[", "sdp_munging_detector", "codec collision",
                     "uninitialized fallback wrapper", "Hardware encoder initialization failed", "InitFallbackEncoder(", "histogram stats" }) {
                if (message.find(unwanted) != std::string::npos) {
                    return;
                }
            }

            log(BV_LOG_WARNING, message.c_str());
        }
    };

    void start_libwebrtc()
    {
        static std::once_flag once;

        std::call_once(once, [] {
#ifdef WEBRTC_WIN
            static webrtc::WinsockInitializer winsock;
#endif
            static LibwebrtcLog sink;

            webrtc::LogMessage::SetLogToStderr(false);
            webrtc::LogMessage::LogToDebug(webrtc::LS_NONE);
            webrtc::LogMessage::AddLogToStream(&sink, webrtc::LS_WARNING);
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

void Engine::Pushed::forget(const std::string& track)
{
    if (screen_audio.track == track) {
        screen_audio = { };
    }

    for (Video& video : videos) {
        if (video.track == track) {
            video = { };
        }
    }
}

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
    dependencies.video_encoder_factory = create_video_encoder_factory(hardware_encoding_);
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
    // Missing when start() did not get as far as its threads.
    if (audio_) {
        thread_->BlockingCall([this] {
            stop_check();
            connection_.reset();
            factory_ = nullptr;
        });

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

void Engine::open(uint64_t connection, webrtc::PeerConnectionInterface::RTCConfiguration configuration)
{
    std::lock_guard lock(pushed_mutex_);
    pushed_ = { .open = true };
    post([this, connection, configuration = std::move(configuration)] { open_connection(connection, configuration); });
}

void Engine::close()
{
    std::lock_guard lock(pushed_mutex_);
    pushed_ = { };

    post([this] {
        connection_.reset();
        update_recording();
    });
}

void Engine::add_video(BvVideoSource kind, std::string track, VideoOptions options)
{
    std::lock_guard lock(pushed_mutex_);

    if (!pushed_.open) {
        return;
    }

    auto source = webrtc::make_ref_counted<VideoSource>(kind == BV_VIDEO_SCREEN);
    source->configure(options);
    pushed_.forget(track);
    pushed_.videos[kind] = { track, source };

    post_to_open([this, kind, track = std::move(track), source = std::move(source), options = std::move(options)](
                     Connection& connection) { connection.add_video(*factory_, kind, track, source, options); });
}

void Engine::add_screen_audio(std::string track, uint32_t kbps)
{
    std::lock_guard lock(pushed_mutex_);

    if (!pushed_.open) {
        return;
    }

    auto source = webrtc::make_ref_counted<ScreenAudioSource>();
    pushed_.forget(track);
    pushed_.screen_audio = { track, source };

    post_to_open([this, track = std::move(track), source = std::move(source), kbps](Connection& connection) {
        connection.add_screen_audio(*factory_, track, source, kbps);
    });
}

void Engine::remove_track(std::string track)
{
    std::lock_guard lock(pushed_mutex_);
    pushed_.forget(track);

    post_to_open([this, track = std::move(track)](Connection& connection) {
        connection.remove_track(track);
        update_recording();
    });
}

bool Engine::push_video(BvVideoSource kind, const BvFrameInput& frame)
{
    webrtc::scoped_refptr<VideoSource> source;

    {
        std::lock_guard lock(pushed_mutex_);
        source = pushed_.videos[kind].source;
    }

    return source && source->push(frame);
}

bool Engine::push_screen_audio(const int16_t* samples)
{
    webrtc::scoped_refptr<ScreenAudioSource> source;

    {
        std::lock_guard lock(pushed_mutex_);
        source = pushed_.screen_audio.source;
    }

    if (!source) {
        return false;
    }

    source->push(samples);

    return true;
}

void Engine::open_connection(
    uint64_t connection, const webrtc::PeerConnectionInterface::RTCConfiguration& configuration)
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

void Engine::add_microphone(const std::string& track)
{
    if (connection_ && ensure_audio(0)) {
        connection_->add_microphone(*factory_, track);
        update_recording();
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

    // While the check held the microphone, libwebrtc could not stop it for the muted call.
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
