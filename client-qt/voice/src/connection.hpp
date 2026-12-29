// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat_voice.h"

#include "api/jsep.h"
#include "api/peer_connection_interface.h"
#include "api/scoped_refptr.h"

#include <cstdint>
#include <map>
#include <memory>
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

    void add_microphone(webrtc::PeerConnectionFactoryInterface& factory, const std::string& track);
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
    };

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

    // By mid.
    std::map<std::string, RemoteTrack> remote_tracks_;
    std::map<std::string, float> volumes_;

    // Candidates that arrived before the first answer.
    std::vector<std::unique_ptr<webrtc::IceCandidate>> pending_candidates_;
    bool answered_ = false;
};

} // namespace binguschat::voice
