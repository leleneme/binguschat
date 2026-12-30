// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "audio_device.hpp"
#include "binguschat_voice.h"
#include "capture_processor.hpp"
#include "microphone_check.hpp"
#include "screen_audio.hpp"
#include "video_source.hpp"

#include "absl/functional/any_invocable.h"
#include "api/peer_connection_interface.h"
#include "api/scoped_refptr.h"
#include "rtc_base/thread.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace binguschat::voice {

class Connection;

class Engine {
public:
    using Task = absl::AnyInvocable<void() &&>;
    using ConnectionTask = absl::AnyInvocable<void(Connection&) &&>;

    static std::unique_ptr<Engine> create(BvEventCallback callback, BvFrameCallback frames, void* user);
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Runs the task on the engine thread, after those posted before it.
    void post(Task task);
    // As post, for the open connection.
    void post_to_open(ConnectionTask task);
    // As post, dropped unless the connection with this serial is still open.
    void post_to(uint64_t serial, ConnectionTask task);

    // From any thread. These change at once what the pushes reach, and post the rest, in the order of
    // the commands.
    void open(uint64_t connection, webrtc::PeerConnectionInterface::RTCConfiguration configuration);
    void close();
    void add_video(BvVideoSource kind, std::string track, VideoOptions options);
    void add_screen_audio(std::string track, uint32_t kbps);
    void remove_track(std::string track);

    // Any thread; false when there is no such track, or the frame is not valid.
    bool push_video(BvVideoSource kind, const BvFrameInput& frame);
    bool push_screen_audio(const int16_t* samples);

    // Engine thread only.
    void add_microphone(const std::string& track);
    void set_microphone_check(BvMicrophoneCheck mode, uint64_t request);
    void set_muted(bool muted);
    void set_deafened(bool deafened);
    void list_devices(BvAudioKind kind, uint64_t request);
    void select_device(BvAudioKind kind, const std::string& name, uint64_t request);

    CaptureSettings& capture_settings() { return *capture_settings_; }
    std::atomic<bool>& hardware_encoding() { return *hardware_encoding_; }

    // Any thread.
    BvFrameCallback frame_callback() const { return frames_; }
    void* user() const { return user_; }

    // Engine thread only.
    void emit(const BvEvent& event);
    void emit_error(uint64_t connection, uint64_t request, BvErrorCode code, const std::string& message);

    bool muted() const { return muted_; }
    // Any thread.
    bool deafened() const { return deafened_.load(); }
    webrtc::Thread* signaling_thread() const { return signaling_.get(); }

private:
    // The open connection's tracks that are fed from outside, as the push commands see them.
    struct Pushed {
        struct Video {
            std::string track;
            webrtc::scoped_refptr<VideoSource> source;
        };

        struct ScreenAudio {
            std::string track;
            webrtc::scoped_refptr<ScreenAudioSource> source;
        };

        bool open = false;

        // By BvVideoSource.
        Video videos[2] { };
        ScreenAudio screen_audio { };

        void forget(const std::string& track);
    };

    Engine(BvEventCallback callback, BvFrameCallback frames, void* user);

    bool start();
    void open_connection(uint64_t connection, const webrtc::PeerConnectionInterface::RTCConfiguration& configuration);
    bool ensure_audio(uint64_t request);
    // Opens the microphone only while a call or the check needs it.
    void update_recording();
    void stop_check();
    void start_check(bool listen, uint64_t request);

    const BvEventCallback callback_;
    const BvFrameCallback frames_;
    void* const user_;

    std::unique_ptr<webrtc::Thread> network_;
    std::unique_ptr<webrtc::Thread> worker_;
    std::unique_ptr<webrtc::Thread> signaling_;
    std::unique_ptr<webrtc::Thread> thread_;

    std::shared_ptr<CaptureSettings> capture_settings_ = std::make_shared<CaptureSettings>();
    std::shared_ptr<std::atomic<bool>> hardware_encoding_ = std::make_shared<std::atomic<bool>>(true);
    std::shared_ptr<CaptureLevel> capture_level_ = std::make_shared<CaptureLevel>();
    webrtc::scoped_refptr<webrtc::AudioProcessing> processing_;
    webrtc::scoped_refptr<AudioDevice> audio_;
    webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory_;
    std::unique_ptr<Connection> connection_;
    std::unique_ptr<MicrophoneCheck> check_;

    std::mutex pushed_mutex_;
    Pushed pushed_;

    uint64_t serial_ = 0;
    bool muted_ = false;
    std::atomic<bool> deafened_ { false };
};

} // namespace binguschat::voice
