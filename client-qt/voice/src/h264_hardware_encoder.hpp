// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "api/video_codecs/sdp_video_format.h"
#include "api/video_codecs/video_encoder.h"

#include <memory>

namespace binguschat::voice {

// Encodes a shared screen; InitEncode asks for the software fallback for anything else.
std::unique_ptr<webrtc::VideoEncoder> create_h264_hardware_encoder(const webrtc::SdpVideoFormat& format);

} // namespace binguschat::voice
