// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "api/peer_connection_interface.h"
#include "api/rtp_parameters.h"
#include "api/video_codecs/video_decoder_factory.h"
#include "api/video_codecs/video_encoder_factory.h"

#include <atomic>
#include <memory>
#include <vector>

namespace binguschat::voice {

// Software codecs, but for a shared screen where the GPU can encode H.264.
// `hardware` may change at any time; see bv_set_hardware_encoding.
std::unique_ptr<webrtc::VideoEncoderFactory> create_video_encoder_factory(
    std::shared_ptr<const std::atomic<bool>> hardware);
std::unique_ptr<webrtc::VideoDecoderFactory> create_video_decoder_factory();

// In the order to send with: H.264, then VP8, then what repairs them.
std::vector<webrtc::RtpCodecCapability> video_send_codecs(webrtc::PeerConnectionFactoryInterface& factory);

} // namespace binguschat::voice
