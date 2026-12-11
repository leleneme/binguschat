// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "api/video/color_space.h"
#include "api/video/video_frame.h"
#include "api/video/video_rotation.h"
#include "api/video_codecs/h264_profile_level_id.h"
#include "api/video_codecs/sdp_video_format.h"
#include "api/video_codecs/video_codec.h"
#include "api/video_codecs/video_encoder.h"
#include "common_video/h264/h264_bitstream_parser.h"
#include "modules/video_coding/codecs/h264/include/h264_globals.h"

#include "ffmpeg_library.h"

namespace livekit_ffi {

class FFmpegH264Encoder : public webrtc::VideoEncoder {
 public:
  // Whether the FFmpeg libraries load and one of the hardware encoders is built into them.
  static bool IsAvailable();

  explicit FFmpegH264Encoder(const webrtc::SdpVideoFormat& format);
  ~FFmpegH264Encoder() override;

  int InitEncode(const webrtc::VideoCodec* codec_settings,
                 const Settings& settings) override;
  int32_t RegisterEncodeCompleteCallback(
      webrtc::EncodedImageCallback* callback) override;
  int32_t Release() override;
  int32_t Encode(const webrtc::VideoFrame& frame,
                 const std::vector<webrtc::VideoFrameType>* frame_types) override;
  void SetRates(const RateControlParameters& parameters) override;
  EncoderInfo GetEncoderInfo() const override;

 private:
  enum class Kind { kNvenc, kVaapi, kMediaFoundation };

  struct Candidate {
    const char* name;
    Kind kind;
  };

  struct FrameInfo {
    int64_t pts = 0;
    uint32_t rtp_timestamp = 0;
    int64_t render_time_ms = 0;
    int64_t ntp_time_ms = 0;
    webrtc::VideoRotation rotation = webrtc::kVideoRotation_0;
    std::optional<webrtc::ColorSpace> color_space;
  };

  static const std::vector<Candidate>& Candidates();

  bool OpenAny();
  bool OpenCandidate(const Candidate& candidate, bool with_profile,
                     std::string& error);
  bool OpenVaapiFrames(AVCodecContext* context, std::string& error);
  void Close();
  bool ApplyRates();
  bool Reopen();
  bool Upload(const webrtc::VideoFrame& frame, AVFrame** to_send);
  int32_t Drain();

  const FFmpegLibrary* const ffmpeg_;
  const webrtc::H264PacketizationMode packetization_mode_;
  std::optional<webrtc::H264Profile> profile_;

  webrtc::EncodedImageCallback* callback_ = nullptr;
  webrtc::H264BitstreamParser parser_;

  int width_ = 0;
  int height_ = 0;
  bool screen_ = false;
  bool sending_ = true;
  bool key_requested_ = true;

  uint32_t target_bps_ = 0;
  int framerate_ = 30;
  uint32_t applied_bps_ = 0;
  int applied_framerate_ = 0;
  int64_t last_apply_ms_ = 0;

  const Candidate* candidate_ = nullptr;
  bool applied_profile_ = true;
  AVCodecContext* context_ = nullptr;
  AVBufferRef* hw_device_ = nullptr;
  AVBufferRef* hw_frames_ = nullptr;
  AVFrame* sw_frame_ = nullptr;
  AVFrame* hw_frame_ = nullptr;
  AVPacket* packet_ = nullptr;

  int64_t next_pts_ = 0;
  std::deque<FrameInfo> pending_;
};

}  // namespace livekit_ffi
