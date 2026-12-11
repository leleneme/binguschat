// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "h264_encoder_impl.h"

#include <algorithm>
#include <climits>
#include <cerrno>
#include <cmath>
#include <limits>
#include <span>
#include <utility>

#include "api/video/encoded_image.h"
#include "api/video/video_codec_type.h"
#include "api/video/video_content_type.h"
#include "api/video/video_frame_buffer.h"
#include "api/video/video_timing.h"
#include "modules/video_coding/include/video_codec_interface.h"
#include "modules/video_coding/include/video_error_codes.h"
#include "modules/video_coding/codecs/h264/include/h264.h"
#include "rtc_base/logging.h"
#include "rtc_base/time_utils.h"
#include "third_party/libyuv/include/libyuv/convert_from.h"
#include "third_party/libyuv/include/libyuv/planar_functions.h"

namespace livekit_ffi {

namespace {

constexpr int kGopSize = 100000;
constexpr uint32_t kDefaultBitrateBps = 500000;
constexpr double kRateChangeThreshold = 0.15;
constexpr double kFramerateChangeThreshold = 0.2;
constexpr int64_t kMinRateApplyIntervalMs = 1000;
constexpr size_t kMaxPendingFrames = 32;

void SetOption(const FFmpegLibrary* ffmpeg,
               AVDictionary** options,
               const char* key,
               const char* value) {
  ffmpeg->av_dict_set(options, key, value, 0);
}

int ProfileToFFmpeg(webrtc::H264Profile profile, bool constrained_baseline) {
  switch (profile) {
    case webrtc::H264Profile::kProfileConstrainedBaseline:
      return constrained_baseline ? AV_PROFILE_H264_CONSTRAINED_BASELINE
                                  : AV_PROFILE_H264_BASELINE;
    case webrtc::H264Profile::kProfileBaseline:
      return AV_PROFILE_H264_BASELINE;
    case webrtc::H264Profile::kProfileMain:
      return AV_PROFILE_H264_MAIN;
    case webrtc::H264Profile::kProfileConstrainedHigh:
    case webrtc::H264Profile::kProfileHigh:
      return AV_PROFILE_H264_HIGH;
    case webrtc::H264Profile::kProfilePredictiveHigh444:
      return AV_PROFILE_UNKNOWN;
  }
  return AV_PROFILE_UNKNOWN;
}

const char* ProfileToNvenc(webrtc::H264Profile profile) {
  switch (profile) {
    case webrtc::H264Profile::kProfileConstrainedBaseline:
    case webrtc::H264Profile::kProfileBaseline:
      return "baseline";
    case webrtc::H264Profile::kProfileMain:
      return "main";
    case webrtc::H264Profile::kProfileConstrainedHigh:
    case webrtc::H264Profile::kProfileHigh:
      return "high";
    case webrtc::H264Profile::kProfilePredictiveHigh444:
      return nullptr;
  }
  return nullptr;
}

}  // namespace

const std::vector<FFmpegH264Encoder::Candidate>&
FFmpegH264Encoder::Candidates() {
#if defined(_WIN32)
  static const std::vector<Candidate> candidates = {
      {"h264_mf", Kind::kMediaFoundation},
  };
#else
  static const std::vector<Candidate> candidates = {
      {"h264_nvenc", Kind::kNvenc},
      {"h264_vaapi", Kind::kVaapi},
  };
#endif
  return candidates;
}

bool FFmpegH264Encoder::IsAvailable() {
  const FFmpegLibrary* ffmpeg = FFmpegLibrary::Get();
  if (!ffmpeg) {
    return false;
  }

  for (const Candidate& candidate : Candidates()) {
    if (ffmpeg->avcodec_find_encoder_by_name(candidate.name)) {
      return true;
    }
  }

  RTC_LOG(LS_INFO) << "FFmpeg has no hardware H.264 encoder";
  return false;
}

FFmpegH264Encoder::FFmpegH264Encoder(const webrtc::SdpVideoFormat& format)
    : ffmpeg_(FFmpegLibrary::Get()),
      packetization_mode_(
          webrtc::H264EncoderSettings::Parse(format).packetization_mode) {
  auto profile_level_id =
      webrtc::ParseSdpForH264ProfileLevelId(format.parameters);
  if (profile_level_id) {
    profile_ = profile_level_id->profile;
  }
}

FFmpegH264Encoder::~FFmpegH264Encoder() {
  Release();
}

int FFmpegH264Encoder::InitEncode(const webrtc::VideoCodec* codec_settings,
                                  const Settings&) {
  if (!ffmpeg_ || !codec_settings ||
      codec_settings->codecType != webrtc::kVideoCodecH264 ||
      codec_settings->width < 2 || codec_settings->height < 2 ||
      codec_settings->maxFramerate == 0) {
    return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
  }

  Release();

  width_ = codec_settings->width;
  height_ = codec_settings->height;
  screen_ = codec_settings->mode == webrtc::VideoCodecMode::kScreensharing;
  framerate_ = static_cast<int>(codec_settings->maxFramerate);
  target_bps_ = codec_settings->startBitrate * 1000;
  if (target_bps_ == 0) {
    target_bps_ = kDefaultBitrateBps;
  }

  sending_ = true;
  key_requested_ = true;
  next_pts_ = 0;

  if (!OpenAny()) {
    return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
  }

  return WEBRTC_VIDEO_CODEC_OK;
}

int32_t FFmpegH264Encoder::RegisterEncodeCompleteCallback(
    webrtc::EncodedImageCallback* callback) {
  callback_ = callback;
  return WEBRTC_VIDEO_CODEC_OK;
}

int32_t FFmpegH264Encoder::Release() {
  Close();
  candidate_ = nullptr;
  return WEBRTC_VIDEO_CODEC_OK;
}

bool FFmpegH264Encoder::OpenAny() {
  std::string errors;

  for (const Candidate& candidate : Candidates()) {
    std::string error;

    bool opened = OpenCandidate(candidate, true, error);
    if (!opened && profile_) {
      std::string retry_error;
      opened = OpenCandidate(candidate, false, retry_error);
    }

    if (opened) {
      candidate_ = &candidate;
      RTC_LOG(LS_INFO) << "FFmpeg H.264 encoder: " << candidate.name << " "
                       << width_ << "x" << height_;
      return true;
    }

    if (!errors.empty()) {
      errors += ", ";
    }
    errors += std::string(candidate.name) + ": " + error;
  }

  RTC_LOG(LS_INFO) << "FFmpeg H.264 encoder: none opened (" << errors
                   << "), using software " << width_ << "x" << height_;
  return false;
}

bool FFmpegH264Encoder::OpenCandidate(const Candidate& candidate,
                                      bool with_profile,
                                      std::string& error) {
  const AVCodec* codec = ffmpeg_->avcodec_find_encoder_by_name(candidate.name);
  if (!codec) {
    error = "not built into FFmpeg";
    return false;
  }

  context_ = ffmpeg_->avcodec_alloc_context3(codec);
  if (!context_) {
    error = "out of memory";
    return false;
  }

  const int64_t bit_rate = target_bps_;

  context_->width = width_;
  context_->height = height_;
  context_->pix_fmt = candidate.kind == Kind::kVaapi ? AV_PIX_FMT_VAAPI
                                                     : AV_PIX_FMT_NV12;
  context_->time_base = {1, framerate_};
  context_->framerate = {framerate_, 1};
  context_->bit_rate = bit_rate;
  context_->rc_max_rate = bit_rate;
  context_->rc_buffer_size = static_cast<int>(
      std::clamp<int64_t>(bit_rate / 2, 1, std::numeric_limits<int>::max()));
  context_->gop_size = kGopSize;
  context_->max_b_frames = 0;
  context_->flags |= AV_CODEC_FLAG_LOW_DELAY;
  context_->flags &= ~AV_CODEC_FLAG_GLOBAL_HEADER;

  AVDictionary* options = nullptr;

  switch (candidate.kind) {
    case Kind::kNvenc:
      SetOption(ffmpeg_, &options, "preset", screen_ ? "p2" : "p1");
      SetOption(ffmpeg_, &options, "tune", screen_ ? "ll" : "ull");
      SetOption(ffmpeg_, &options, "zerolatency", "1");
      SetOption(ffmpeg_, &options, "delay", "0");
      SetOption(ffmpeg_, &options, "rc", "cbr");
      SetOption(ffmpeg_, &options, "forced-idr", "1");
      if (with_profile && profile_ && ProfileToNvenc(*profile_)) {
        SetOption(ffmpeg_, &options, "profile", ProfileToNvenc(*profile_));
      }
      break;

    case Kind::kVaapi:
      SetOption(ffmpeg_, &options, "rc_mode", "CBR");
      SetOption(ffmpeg_, &options, "async_depth", "1");
      if (with_profile && profile_) {
        context_->profile = ProfileToFFmpeg(*profile_, true);
      }
      if (!OpenVaapiFrames(context_, error)) {
        ffmpeg_->av_dict_free(&options);
        Close();
        return false;
      }
      break;

    case Kind::kMediaFoundation:
      SetOption(ffmpeg_, &options, "rate_control", "cbr");
      SetOption(ffmpeg_, &options, "hw_encoding", "1");
      if (screen_) {
        SetOption(ffmpeg_, &options, "scenario", "display_remoting");
      }
      if (with_profile && profile_) {
        context_->profile = ProfileToFFmpeg(*profile_, false);
      }
      break;
  }

  const int result = ffmpeg_->avcodec_open2(context_, codec, &options);
  ffmpeg_->av_dict_free(&options);
  if (result < 0) {
    error = ffmpeg_->ErrorString(result);
    Close();
    return false;
  }

  sw_frame_ = ffmpeg_->av_frame_alloc();
  hw_frame_ = ffmpeg_->av_frame_alloc();
  packet_ = ffmpeg_->av_packet_alloc();
  if (!sw_frame_ || !hw_frame_ || !packet_) {
    error = "out of memory";
    Close();
    return false;
  }

  sw_frame_->format = AV_PIX_FMT_NV12;
  sw_frame_->width = width_;
  sw_frame_->height = height_;
  if (ffmpeg_->av_frame_get_buffer(sw_frame_, 0) < 0) {
    error = "out of memory";
    Close();
    return false;
  }

  applied_profile_ = with_profile;
  applied_bps_ = target_bps_;
  applied_framerate_ = framerate_;
  last_apply_ms_ = webrtc::TimeMillis();

  return true;
}

bool FFmpegH264Encoder::OpenVaapiFrames(AVCodecContext* context,
                                        std::string& error) {
  int result = ffmpeg_->av_hwdevice_ctx_create(
      &hw_device_, AV_HWDEVICE_TYPE_VAAPI, nullptr, nullptr, 0);
  if (result < 0) {
    error = "no VA-API device: " + ffmpeg_->ErrorString(result);
    return false;
  }

  hw_frames_ = ffmpeg_->av_hwframe_ctx_alloc(hw_device_);
  if (!hw_frames_) {
    error = "out of memory";
    return false;
  }

  auto* frames = reinterpret_cast<AVHWFramesContext*>(hw_frames_->data);
  frames->format = AV_PIX_FMT_VAAPI;
  frames->sw_format = AV_PIX_FMT_NV12;
  frames->width = width_;
  frames->height = height_;
  frames->initial_pool_size = 8;

  result = ffmpeg_->av_hwframe_ctx_init(hw_frames_);
  if (result < 0) {
    error = "VA-API frames: " + ffmpeg_->ErrorString(result);
    return false;
  }

  context->hw_frames_ctx = ffmpeg_->av_buffer_ref(hw_frames_);
  return context->hw_frames_ctx != nullptr;
}

void FFmpegH264Encoder::Close() {
  if (!ffmpeg_) {
    return;
  }

  if (packet_) {
    ffmpeg_->av_packet_free(&packet_);
  }
  if (sw_frame_) {
    ffmpeg_->av_frame_free(&sw_frame_);
  }
  if (hw_frame_) {
    ffmpeg_->av_frame_free(&hw_frame_);
  }
  if (context_) {
    ffmpeg_->avcodec_free_context(&context_);
  }
  if (hw_frames_) {
    ffmpeg_->av_buffer_unref(&hw_frames_);
  }
  if (hw_device_) {
    ffmpeg_->av_buffer_unref(&hw_device_);
  }

  pending_.clear();
}

bool FFmpegH264Encoder::Reopen() {
  Close();

  if (!candidate_) {
    return false;
  }

  std::string error;
  if (!OpenCandidate(*candidate_, applied_profile_, error)) {
    RTC_LOG(LS_WARNING) << "FFmpeg H.264 encoder: reopening "
                        << candidate_->name << " failed: " << error;
    return false;
  }

  key_requested_ = true;
  return true;
}

bool FFmpegH264Encoder::ApplyRates() {
  if (!context_ || target_bps_ == 0 || applied_bps_ == 0) {
    return true;
  }

  const double bitrate_change =
      std::abs(static_cast<double>(target_bps_) - applied_bps_) / applied_bps_;
  const double framerate_change =
      std::abs(static_cast<double>(framerate_) - applied_framerate_) /
      applied_framerate_;
  if (bitrate_change < kRateChangeThreshold &&
      framerate_change < kFramerateChangeThreshold) {
    return true;
  }

  if (webrtc::TimeMillis() - last_apply_ms_ < kMinRateApplyIntervalMs) {
    return true;
  }

  if (candidate_->kind != Kind::kNvenc) {
    return Reopen();
  }

  const int64_t bit_rate = target_bps_;
  context_->bit_rate = bit_rate;
  context_->rc_max_rate = bit_rate;
  context_->rc_buffer_size = static_cast<int>(
      std::clamp<int64_t>(bit_rate / 2, 1, std::numeric_limits<int>::max()));
  context_->framerate = {framerate_, 1};

  applied_bps_ = target_bps_;
  applied_framerate_ = framerate_;
  last_apply_ms_ = webrtc::TimeMillis();

  return true;
}

bool FFmpegH264Encoder::Upload(const webrtc::VideoFrame& frame,
                               AVFrame** to_send) {
  webrtc::scoped_refptr<webrtc::VideoFrameBuffer> buffer =
      frame.video_frame_buffer();
  if (buffer->width() != width_ || buffer->height() != height_) {
    buffer = buffer->Scale(width_, height_);
    if (!buffer) {
      return false;
    }
  }

  if (ffmpeg_->av_frame_make_writable(sw_frame_) < 0) {
    return false;
  }

  int result;
  if (buffer->type() == webrtc::VideoFrameBuffer::Type::kNV12) {
    const webrtc::NV12BufferInterface* nv12 = buffer->GetNV12();
    result = libyuv::NV12Copy(nv12->DataY(), nv12->StrideY(), nv12->DataUV(),
                              nv12->StrideUV(), sw_frame_->data[0],
                              sw_frame_->linesize[0], sw_frame_->data[1],
                              sw_frame_->linesize[1], width_, height_);
  } else {
    webrtc::scoped_refptr<webrtc::I420BufferInterface> i420 = buffer->ToI420();
    if (!i420) {
      return false;
    }
    result = libyuv::I420ToNV12(
        i420->DataY(), i420->StrideY(), i420->DataU(), i420->StrideU(),
        i420->DataV(), i420->StrideV(), sw_frame_->data[0],
        sw_frame_->linesize[0], sw_frame_->data[1], sw_frame_->linesize[1],
        width_, height_);
  }
  if (result != 0) {
    return false;
  }

  if (candidate_->kind != Kind::kVaapi) {
    *to_send = sw_frame_;
    return true;
  }

  if (ffmpeg_->av_hwframe_get_buffer(hw_frames_, hw_frame_, 0) < 0) {
    return false;
  }
  if (ffmpeg_->av_hwframe_transfer_data(hw_frame_, sw_frame_, 0) < 0) {
    ffmpeg_->av_frame_unref(hw_frame_);
    return false;
  }

  *to_send = hw_frame_;
  return true;
}

int32_t FFmpegH264Encoder::Encode(
    const webrtc::VideoFrame& frame,
    const std::vector<webrtc::VideoFrameType>* frame_types) {
  if (!context_ || !callback_) {
    return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
  }

  bool key = false;
  if (frame_types && !frame_types->empty()) {
    if ((*frame_types)[0] == webrtc::VideoFrameType::kEmptyFrame) {
      return WEBRTC_VIDEO_CODEC_NO_OUTPUT;
    }
    key = (*frame_types)[0] == webrtc::VideoFrameType::kVideoFrameKey;
  }

  if (!sending_) {
    return WEBRTC_VIDEO_CODEC_NO_OUTPUT;
  }

  if (!ApplyRates()) {
    return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
  }
  key = key || key_requested_;

  AVFrame* to_send = nullptr;
  if (!Upload(frame, &to_send)) {
    RTC_LOG(LS_ERROR) << "FFmpeg H.264 encoder: could not upload the frame";
    return WEBRTC_VIDEO_CODEC_ENCODER_FAILURE;
  }

  to_send->pts = next_pts_++;
  to_send->pict_type = key ? AV_PICTURE_TYPE_I : AV_PICTURE_TYPE_NONE;
  if (key) {
    to_send->flags |= AV_FRAME_FLAG_KEY;
  } else {
    to_send->flags &= ~AV_FRAME_FLAG_KEY;
  }

  FrameInfo info;
  info.pts = to_send->pts;
  info.rtp_timestamp = frame.rtp_timestamp();
  info.render_time_ms = frame.render_time_ms();
  info.ntp_time_ms = frame.ntp_time_ms();
  info.rotation = frame.rotation();
  info.color_space = frame.color_space();
  pending_.push_back(std::move(info));
  if (pending_.size() > kMaxPendingFrames) {
    pending_.pop_front();
  }

  const int result = ffmpeg_->avcodec_send_frame(context_, to_send);
  if (to_send == hw_frame_) {
    ffmpeg_->av_frame_unref(hw_frame_);
  }
  if (result < 0) {
    RTC_LOG(LS_ERROR) << "FFmpeg H.264 encoder: sending a frame failed: "
                      << ffmpeg_->ErrorString(result);
    return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
  }

  if (key) {
    key_requested_ = false;
  }

  return Drain();
}

int32_t FFmpegH264Encoder::Drain() {
  while (true) {
    const int result = ffmpeg_->avcodec_receive_packet(context_, packet_);
    if (result == AVERROR(EAGAIN)) {
      return WEBRTC_VIDEO_CODEC_OK;
    }
    if (result < 0) {
      RTC_LOG(LS_ERROR) << "FFmpeg H.264 encoder: receiving a packet failed: "
                        << ffmpeg_->ErrorString(result);
      return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
    }

    FrameInfo info;
    while (!pending_.empty() && pending_.front().pts < packet_->pts) {
      pending_.pop_front();
    }
    if (!pending_.empty()) {
      info = std::move(pending_.front());
      pending_.pop_front();
    }

    const bool key = (packet_->flags & AV_PKT_FLAG_KEY) != 0;
    const std::span<const uint8_t> data(packet_->data, packet_->size);

    webrtc::EncodedImage image;
    image.SetEncodedData(
        webrtc::EncodedImageBuffer::Create(packet_->data, packet_->size));
    image._encodedWidth = width_;
    image._encodedHeight = height_;
    image._frameType = key ? webrtc::VideoFrameType::kVideoFrameKey
                           : webrtc::VideoFrameType::kVideoFrameDelta;
    image.SetRtpTimestamp(info.rtp_timestamp);
    image.SetColorSpace(info.color_space);
    image.capture_time_ms_ = info.render_time_ms;
    image.ntp_time_ms_ = info.ntp_time_ms;
    image.rotation_ = info.rotation;
    image.content_type_ = screen_ ? webrtc::VideoContentType::SCREENSHARE
                                  : webrtc::VideoContentType::UNSPECIFIED;
    image.timing_.flags = webrtc::VideoSendTiming::kInvalid;

    parser_.ParseBitstream(data);
    image.qp_ = parser_.GetLastSliceQp().value_or(-1);

    webrtc::CodecSpecificInfo codec_specific;
    codec_specific.codecType = webrtc::kVideoCodecH264;
    codec_specific.codecSpecific.H264.packetization_mode = packetization_mode_;
    codec_specific.codecSpecific.H264.temporal_idx = webrtc::kNoTemporalIdx;
    codec_specific.codecSpecific.H264.base_layer_sync = false;
    codec_specific.codecSpecific.H264.idr_frame = key;

    ffmpeg_->av_packet_unref(packet_);

    callback_->OnEncodedImage(image, &codec_specific);
  }
}

void FFmpegH264Encoder::SetRates(const RateControlParameters& parameters) {
  if (parameters.framerate_fps < 1.0) {
    return;
  }

  const uint32_t bps = parameters.bitrate.get_sum_bps();
  if (bps == 0) {
    sending_ = false;
    return;
  }

  if (!sending_) {
    sending_ = true;
    key_requested_ = true;
  }

  target_bps_ = bps;
  framerate_ = static_cast<int>(std::lround(parameters.framerate_fps));
}

webrtc::VideoEncoder::EncoderInfo FFmpegH264Encoder::GetEncoderInfo() const {
  EncoderInfo info;
  info.implementation_name = candidate_
                                 ? std::string("FFmpeg ") + candidate_->name
                                 : "FFmpeg H.264";
  info.is_hardware_accelerated = true;
  info.supports_native_handle = false;
  info.supports_simulcast = false;
  info.requested_resolution_alignment = 2;
  info.scaling_settings = ScalingSettings::kOff;
  info.preferred_pixel_formats = {webrtc::VideoFrameBuffer::Type::kNV12,
                                  webrtc::VideoFrameBuffer::Type::kI420};
  return info;
}

}  // namespace livekit_ffi
