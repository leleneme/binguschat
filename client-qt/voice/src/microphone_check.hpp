// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "capture_processor.hpp"

#include "api/audio/audio_processing.h"
#include "api/peer_connection_interface.h"
#include "api/scoped_refptr.h"
#include "rtc_base/task_utils/repeating_task.h"

#include <memory>

namespace binguschat::voice {

class Engine;

// The microphone processed as for a call, reporting its level. On the engine thread only.
class MicrophoneCheck {
public:
    // Nothing when the connections cannot be set up. `listen` plays the microphone back.
    static std::unique_ptr<MicrophoneCheck> start(Engine& engine, webrtc::PeerConnectionFactoryInterface& factory,
        webrtc::scoped_refptr<webrtc::AudioProcessing> processing, std::shared_ptr<CaptureLevel> level, bool listen);
    ~MicrophoneCheck();

    MicrophoneCheck(const MicrophoneCheck&) = delete;
    MicrophoneCheck& operator=(const MicrophoneCheck&) = delete;

    bool listening() const { return listen_; }

private:
    class Peer;

    MicrophoneCheck(webrtc::scoped_refptr<webrtc::AudioProcessing> processing, bool listen);

    bool connect(webrtc::PeerConnectionFactoryInterface& factory);

    const webrtc::scoped_refptr<webrtc::AudioProcessing> processing_;
    const bool listen_;

    std::unique_ptr<Peer> sender_;
    std::unique_ptr<Peer> receiver_;
    webrtc::RepeatingTaskHandle report_;
};

} // namespace binguschat::voice
