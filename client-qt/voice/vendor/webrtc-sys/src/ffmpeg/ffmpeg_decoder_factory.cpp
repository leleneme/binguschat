// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "ffmpeg_decoder_factory.h"

#include <utility>

#include "api/video_codecs/video_decoder_software_fallback_wrapper.h"
#include "modules/video_coding/codecs/h264/include/h264.h"

#include "h264_decoder_impl.h"

namespace livekit_ffi {

FFmpegVideoDecoderFactory::FFmpegVideoDecoderFactory()
    : supported_formats_(webrtc::SupportedH264DecoderCodecs()) {}

bool FFmpegVideoDecoderFactory::IsSupported() {
  return FFmpegH264Decoder::IsAvailable();
}

std::vector<webrtc::SdpVideoFormat>
FFmpegVideoDecoderFactory::GetSupportedFormats() const {
  return supported_formats_;
}

std::unique_ptr<webrtc::VideoDecoder> FFmpegVideoDecoderFactory::Create(
    const webrtc::Environment& env,
    const webrtc::SdpVideoFormat& format) {
  for (const webrtc::SdpVideoFormat& supported : supported_formats_) {
    if (!format.IsSameCodec(supported)) {
      continue;
    }

    auto hardware = std::make_unique<FFmpegH264Decoder>();

#if defined(WEBRTC_USE_H264)
    return webrtc::CreateVideoDecoderSoftwareFallbackWrapper(
        env, webrtc::H264Decoder::Create(), std::move(hardware));
#else
    (void)env;
    return hardware;
#endif
  }

  return nullptr;
}

}  // namespace livekit_ffi
