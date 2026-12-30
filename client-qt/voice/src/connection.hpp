// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat_voice.h"
#include "screen_audio.hpp"
#include "video_sink.hpp"
#include "video_source.hpp"

#include "api/jsep.h"
#include "api/peer_connection_interface.h"
#include "api/scoped_refptr.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace binguschat::voice {

class Engine;

// One peer connection. Public methods run on the engine thread.
class Connection final : private webrtc::PeerConnectionObserver {
public:
    Connection(Engine& engine, uint64_t id, uint64_t serial);
    ~Connection() override;

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    bool open(webrtc::PeerConnectionFactoryInterface& factory,
        const webrtc::PeerConnectionInterface::RTCConfiguration& configuration);

    uint64_t id() const { return id_; }
    uint64_t serial() const { return serial_; }
    bool has_microphone() const { return microphone_ != nullptr; }

    void add_microphone(webrtc::PeerConnectionFactoryInterface& factory, const std::string& track);
    // Replaces the screen audio already sent.
    void add_screen_audio(webrtc::PeerConnectionFactoryInterface& factory, const std::string& track,
        webrtc::scoped_refptr<ScreenAudioSource> source, uint32_t kbps);
    void set_screen_audio_bitrate(const std::string& track, uint32_t kbps);
    void add_video(webrtc::PeerConnectionFactoryInterface& factory, BvVideoSource kind, const std::string& track,
        webrtc::scoped_refptr<VideoSource> source, const VideoOptions& options);
    void update_video(const std::string& track, const VideoOptions& options);
    void set_video_layers(const std::string& track, uint32_t active);
    void remove_track(const std::string& track);
    void add_receivers(uint32_t audio, uint32_t video);
    void create_offer();
    void set_answer(const std::string& sdp);
    void add_candidate(const std::string& mid, int line, const std::string& candidate);
    void set_volume(const std::string& track, float volume);
    void apply_muted();
    // Deafening and volumes, to every remote audio track.
    void apply_playback();

private:
    // A track the remote description says is sent to us.
    struct RemoteTrack {
        std::string track;
        std::string stream;
        bool audio = false;

        bool operator==(const RemoteTrack&) const = default;
    };

    struct LocalVideo {
        BvVideoSource kind = BV_VIDEO_CAMERA;
        webrtc::scoped_refptr<VideoSource> source;
        webrtc::scoped_refptr<webrtc::VideoTrackInterface> track;
        webrtc::scoped_refptr<webrtc::RtpTransceiverInterface> transceiver;
        size_t layers = 0;
    };

    struct Receiver {
        webrtc::scoped_refptr<webrtc::RtpTransceiverInterface> transceiver;
        std::unique_ptr<VideoSink> sink;

        // The size last told in an event.
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // A send-only section in a stream named after the track; null after failing.
    webrtc::scoped_refptr<webrtc::RtpTransceiverInterface> add_sender(
        webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track,
        std::vector<webrtc::RtpEncodingParameters> encodings);
    bool stop_sending(webrtc::RtpTransceiverInterface& transceiver);
    void set_parameters(webrtc::RtpSenderInterface& sender, const webrtc::RtpParameters& parameters);
    void stop_screen_audio();
    const RemoteTrack* remote_at(const std::optional<std::string>& mid) const;
    void add_video_receiver(webrtc::scoped_refptr<webrtc::RtpTransceiverInterface> transceiver);
    void report_video_sizes();
    LocalVideo* local_video(const std::string& track);
    bool set_encodings(const LocalVideo& video, const VideoOptions& options);
    void choose_start_bitrate();
    void add_start_bitrate(webrtc::SessionDescription& description, webrtc::RtpTransceiverDirection sending) const;

    void OnSignalingChange(webrtc::PeerConnectionInterface::SignalingState) override { }
    void OnDataChannel(webrtc::scoped_refptr<webrtc::DataChannelInterface>) override { }
    void OnIceGatheringChange(webrtc::PeerConnectionInterface::IceGatheringState) override { }
    void OnIceCandidate(const webrtc::IceCandidate* candidate) override;
    void OnConnectionChange(webrtc::PeerConnectionInterface::PeerConnectionState state) override;
    void OnTrack(webrtc::scoped_refptr<webrtc::RtpTransceiverInterface> transceiver) override;

    void offer_created(std::unique_ptr<webrtc::SessionDescriptionInterface> offer);
    void offer_applied(const std::string& sdp);
    void apply_candidate(std::unique_ptr<webrtc::IceCandidate> candidate);
    void answer_applied(std::map<std::string, RemoteTrack> tracks);
    void emit_remote(BvEventKind kind, const RemoteTrack& track);
    void fail(const std::string& message);

    Engine& engine_;
    const uint64_t id_;
    const uint64_t serial_;

    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer_;
    webrtc::scoped_refptr<webrtc::AudioTrackInterface> microphone_;
    webrtc::scoped_refptr<webrtc::RtpTransceiverInterface> microphone_sender_;
    webrtc::scoped_refptr<webrtc::RtpTransceiverInterface> screen_audio_;
    std::string screen_audio_track_;

    std::vector<LocalVideo> local_videos_;
    std::vector<Receiver> video_receivers_;

    // Of the first video sent, for the bandwidth estimate to start from; set once.
    std::optional<int> start_kbps_;
    bool start_chosen_ = false;

    // By mid.
    std::map<std::string, RemoteTrack> remote_tracks_;
    std::map<std::string, float> volumes_;

    // Candidates that arrived before the first answer.
    std::vector<std::unique_ptr<webrtc::IceCandidate>> pending_candidates_;
    bool answered_ = false;
};

} // namespace binguschat::voice
