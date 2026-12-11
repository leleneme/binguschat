// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "ffmpeg_encoder_factory.h"

#include <utility>

#include "api/video_codecs/video_encoder_software_fallback_wrapper.h"
#include "modules/video_coding/codecs/h264/include/h264.h"

#include "h264_encoder_impl.h"

namespace livekit_ffi {

FFmpegVideoEncoderFactory::FFmpegVideoEncoderFactory() {
  supported_formats_.push_back(webrtc::CreateH264Format(
      webrtc::H264Profile::kProfileConstrainedBaseline,
      webrtc::H264Level::kLevel3_1, "1"));
}

bool FFmpegVideoEncoderFactory::IsSupported() {
  return FFmpegH264Encoder::IsAvailable();
}

std::vector<webrtc::SdpVideoFormat>
FFmpegVideoEncoderFactory::GetSupportedFormats() const {
  return supported_formats_;
}

std::vector<webrtc::SdpVideoFormat>
FFmpegVideoEncoderFactory::GetImplementations() const {
  return supported_formats_;
}

std::unique_ptr<webrtc::VideoEncoder> FFmpegVideoEncoderFactory::Create(
    const webrtc::Environment& env,
    const webrtc::SdpVideoFormat& format) {
  for (const webrtc::SdpVideoFormat& supported : supported_formats_) {
    if (!format.IsSameCodec(supported)) {
      continue;
    }

    auto hardware = std::make_unique<FFmpegH264Encoder>(format);

#if defined(WEBRTC_USE_H264)
    auto software = webrtc::CreateH264Encoder(
        env, webrtc::H264EncoderSettings::Parse(format));
    return webrtc::CreateVideoEncoderSoftwareFallbackWrapper(
        env, std::move(software), std::move(hardware), false);
#else
    (void)env;
    return hardware;
#endif
  }

  return nullptr;
}

}  // namespace livekit_ffi
