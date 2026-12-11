// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "api/scoped_refptr.h"
#include "api/video/color_space.h"
#include "api/video/encoded_image.h"
#include "api/video/video_frame.h"
#include "api/video/video_frame_buffer.h"
#include "api/video/video_rotation.h"
#include "api/video_codecs/video_decoder.h"
#include "common_video/include/video_frame_buffer_pool.h"

#include "ffmpeg_library.h"

namespace livekit_ffi {

class FFmpegH264Decoder : public webrtc::VideoDecoder {
 public:
  // Whether the FFmpeg libraries load and their H.264 decoder supports one of the hardware devices.
  static bool IsAvailable();

  FFmpegH264Decoder();
  ~FFmpegH264Decoder() override;

  // Fails when no hardware device can be created, so a software decoder takes over at once.
  bool Configure(const Settings& settings) override;
  int32_t Decode(const webrtc::EncodedImage& input_image,
                 int64_t render_time_ms) override;
  int32_t RegisterDecodeCompleteCallback(
      webrtc::DecodedImageCallback* callback) override;
  int32_t Release() override;
  DecoderInfo GetDecoderInfo() const override;
  const char* ImplementationName() const override;

 private:
  struct FrameInfo {
    int64_t pts = 0;
    uint32_t rtp_timestamp = 0;
    int64_t ntp_time_ms = 0;
    webrtc::VideoRotation rotation = webrtc::kVideoRotation_0;
    std::optional<webrtc::ColorSpace> color_space;
  };

  static const std::vector<AVHWDeviceType>& Devices();
  static AVPixelFormat GetFormat(AVCodecContext* context,
                                 const AVPixelFormat* formats);

  bool OpenAny(const AVCodec* codec);
  bool OpenDevice(const AVCodec* codec, AVHWDeviceType type,
                  std::string& error);
  static AVPixelFormat FindHwFormat(const FFmpegLibrary* ffmpeg,
                                    const AVCodec* codec,
                                    AVHWDeviceType type);
  void Close();
  int32_t DrainFrames();
  int32_t Convert(const AVFrame* decoded,
                  webrtc::scoped_refptr<webrtc::VideoFrameBuffer>* buffer);
  int32_t ErrorCode(int error);

  const FFmpegLibrary* const ffmpeg_;

  webrtc::DecodedImageCallback* callback_ = nullptr;
  webrtc::VideoFrameBufferPool pool_;

  AVPixelFormat hw_pix_fmt_ = AV_PIX_FMT_NONE;
  const char* device_name_ = nullptr;
  bool need_key_ = true;

  AVCodecContext* context_ = nullptr;
  AVBufferRef* hw_device_ = nullptr;
  AVFrame* frame_ = nullptr;
  AVFrame* sw_frame_ = nullptr;
  AVPacket* packet_ = nullptr;

  int64_t next_pts_ = 0;
  std::deque<FrameInfo> pending_;
};

}  // namespace livekit_ffi
