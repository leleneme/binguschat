// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "h264_decoder_impl.h"

#include <cerrno>
#include <utility>

#include "api/video/i420_buffer.h"
#include "api/video/nv12_buffer.h"
#include "api/video/video_codec_type.h"
#include "modules/video_coding/include/video_error_codes.h"
#include "rtc_base/logging.h"
#include "third_party/libyuv/include/libyuv/planar_functions.h"

namespace livekit_ffi {

namespace {

constexpr size_t kMaxPendingFrames = 32;

}  // namespace

const std::vector<AVHWDeviceType>& FFmpegH264Decoder::Devices() {
#if defined(_WIN32)
  static const std::vector<AVHWDeviceType> devices = {
      AV_HWDEVICE_TYPE_D3D11VA,
  };
#else
  static const std::vector<AVHWDeviceType> devices = {
      AV_HWDEVICE_TYPE_CUDA,
      AV_HWDEVICE_TYPE_VAAPI,
  };
#endif
  return devices;
}

AVPixelFormat FFmpegH264Decoder::FindHwFormat(const FFmpegLibrary* ffmpeg,
                                              const AVCodec* codec,
                                              AVHWDeviceType type) {
  for (int i = 0;; ++i) {
    const AVCodecHWConfig* config = ffmpeg->avcodec_get_hw_config(codec, i);
    if (!config) {
      return AV_PIX_FMT_NONE;
    }

    if ((config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) &&
        config->device_type == type) {
      return config->pix_fmt;
    }
  }
}

bool FFmpegH264Decoder::IsAvailable() {
  const FFmpegLibrary* ffmpeg = FFmpegLibrary::Get();
  if (!ffmpeg) {
    return false;
  }

  const AVCodec* codec = ffmpeg->avcodec_find_decoder(AV_CODEC_ID_H264);
  if (codec) {
    for (AVHWDeviceType type : Devices()) {
      if (FindHwFormat(ffmpeg, codec, type) != AV_PIX_FMT_NONE) {
        return true;
      }
    }
  }

  RTC_LOG(LS_INFO) << "FFmpeg has no hardware H.264 decoder";
  return false;
}

FFmpegH264Decoder::FFmpegH264Decoder() : ffmpeg_(FFmpegLibrary::Get()) {}

FFmpegH264Decoder::~FFmpegH264Decoder() {
  Release();
}

bool FFmpegH264Decoder::Configure(const Settings& settings) {
  if (!ffmpeg_ || settings.codec_type() != webrtc::kVideoCodecH264) {
    return false;
  }

  Release();

  if (settings.buffer_pool_size()) {
    pool_.Resize(*settings.buffer_pool_size());
  }

  const AVCodec* codec = ffmpeg_->avcodec_find_decoder(AV_CODEC_ID_H264);
  if (!codec) {
    RTC_LOG(LS_INFO) << "FFmpeg H.264 decoder: not built into FFmpeg, "
                        "using software";
    return false;
  }

  return OpenAny(codec);
}

bool FFmpegH264Decoder::OpenAny(const AVCodec* codec) {
  std::string errors;

  for (AVHWDeviceType type : Devices()) {
    std::string error;

    if (OpenDevice(codec, type, error)) {
      device_name_ = ffmpeg_->av_hwdevice_get_type_name(type);
      RTC_LOG(LS_INFO) << "FFmpeg H.264 decoder: " << device_name_;
      return true;
    }

    if (!errors.empty()) {
      errors += ", ";
    }
    errors += std::string(ffmpeg_->av_hwdevice_get_type_name(type)) + ": " +
              error;
  }

  RTC_LOG(LS_INFO) << "FFmpeg H.264 decoder: no hardware device (" << errors
                   << "), using software";
  return false;
}

bool FFmpegH264Decoder::OpenDevice(const AVCodec* codec,
                                   AVHWDeviceType type,
                                   std::string& error) {
  hw_pix_fmt_ = FindHwFormat(ffmpeg_, codec, type);
  if (hw_pix_fmt_ == AV_PIX_FMT_NONE) {
    error = "not supported by the decoder";
    return false;
  }

  int result =
      ffmpeg_->av_hwdevice_ctx_create(&hw_device_, type, nullptr, nullptr, 0);
  if (result < 0) {
    error = ffmpeg_->ErrorString(result);
    Close();
    return false;
  }

  context_ = ffmpeg_->avcodec_alloc_context3(codec);
  frame_ = ffmpeg_->av_frame_alloc();
  sw_frame_ = ffmpeg_->av_frame_alloc();
  packet_ = ffmpeg_->av_packet_alloc();
  if (!context_ || !frame_ || !sw_frame_ || !packet_) {
    error = "out of memory";
    Close();
    return false;
  }

  context_->hw_device_ctx = ffmpeg_->av_buffer_ref(hw_device_);
  if (!context_->hw_device_ctx) {
    error = "out of memory";
    Close();
    return false;
  }

  context_->opaque = this;
  context_->get_format = &FFmpegH264Decoder::GetFormat;
  context_->thread_count = 1;
  context_->flags |= AV_CODEC_FLAG_LOW_DELAY;

  result = ffmpeg_->avcodec_open2(context_, codec, nullptr);
  if (result < 0) {
    error = ffmpeg_->ErrorString(result);
    Close();
    return false;
  }

  need_key_ = true;
  next_pts_ = 0;

  return true;
}

AVPixelFormat FFmpegH264Decoder::GetFormat(AVCodecContext* context,
                                           const AVPixelFormat* formats) {
  const auto* self = static_cast<const FFmpegH264Decoder*>(context->opaque);

  for (const AVPixelFormat* format = formats; *format != AV_PIX_FMT_NONE;
       ++format) {
    if (*format == self->hw_pix_fmt_) {
      return *format;
    }
  }

  return AV_PIX_FMT_NONE;
}

int32_t FFmpegH264Decoder::RegisterDecodeCompleteCallback(
    webrtc::DecodedImageCallback* callback) {
  callback_ = callback;
  return WEBRTC_VIDEO_CODEC_OK;
}

int32_t FFmpegH264Decoder::Release() {
  Close();
  device_name_ = nullptr;
  return WEBRTC_VIDEO_CODEC_OK;
}

void FFmpegH264Decoder::Close() {
  if (!ffmpeg_) {
    return;
  }

  if (packet_) {
    ffmpeg_->av_packet_free(&packet_);
  }
  if (frame_) {
    ffmpeg_->av_frame_free(&frame_);
  }
  if (sw_frame_) {
    ffmpeg_->av_frame_free(&sw_frame_);
  }
  if (context_) {
    ffmpeg_->avcodec_free_context(&context_);
  }
  if (hw_device_) {
    ffmpeg_->av_buffer_unref(&hw_device_);
  }

  hw_pix_fmt_ = AV_PIX_FMT_NONE;
  pending_.clear();
}

webrtc::VideoDecoder::DecoderInfo FFmpegH264Decoder::GetDecoderInfo() const {
  DecoderInfo info;
  info.implementation_name = "FFmpeg";
  info.is_hardware_accelerated = true;
  return info;
}

const char* FFmpegH264Decoder::ImplementationName() const {
  return "FFmpeg";
}

int32_t FFmpegH264Decoder::ErrorCode(int error) {
  RTC_LOG(LS_WARNING) << "FFmpeg H.264 decoder"
                      << (device_name_ ? std::string(" (") + device_name_ + ")"
                                       : std::string())
                      << ": " << ffmpeg_->ErrorString(error);

  if (error == AVERROR_INVALIDDATA) {
    ffmpeg_->avcodec_flush_buffers(context_);
    pending_.clear();
    need_key_ = true;
    return WEBRTC_VIDEO_CODEC_ERROR;
  }

  return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
}

int32_t FFmpegH264Decoder::Decode(const webrtc::EncodedImage& input_image,
                                  int64_t) {
  if (!context_ || !callback_) {
    return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
  }

  if (!input_image.data() || input_image.size() == 0) {
    return WEBRTC_VIDEO_CODEC_ERROR;
  }

  if (need_key_) {
    if (!input_image.IsKey()) {
      return WEBRTC_VIDEO_CODEC_ERROR;
    }
    need_key_ = false;
  }

  FrameInfo info;
  info.pts = next_pts_++;
  info.rtp_timestamp = input_image.RtpTimestamp();
  info.ntp_time_ms = input_image.NtpTimeMs();
  info.rotation = input_image.rotation();
  if (input_image.ColorSpace()) {
    info.color_space = *input_image.ColorSpace();
  }

  packet_->data = const_cast<uint8_t*>(input_image.data());
  packet_->size = static_cast<int>(input_image.size());
  packet_->pts = info.pts;

  pending_.push_back(std::move(info));
  if (pending_.size() > kMaxPendingFrames) {
    pending_.pop_front();
  }

  const int result = ffmpeg_->avcodec_send_packet(context_, packet_);
  ffmpeg_->av_packet_unref(packet_);
  if (result < 0) {
    return ErrorCode(result);
  }

  return DrainFrames();
}

int32_t FFmpegH264Decoder::DrainFrames() {
  for (;;) {
    ffmpeg_->av_frame_unref(frame_);

    const int result = ffmpeg_->avcodec_receive_frame(context_, frame_);
    if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) {
      return WEBRTC_VIDEO_CODEC_OK;
    }
    if (result < 0) {
      return ErrorCode(result);
    }

    FrameInfo info;
    while (!pending_.empty() && pending_.front().pts < frame_->pts) {
      pending_.pop_front();
    }
    if (!pending_.empty() && pending_.front().pts == frame_->pts) {
      info = std::move(pending_.front());
      pending_.pop_front();
    } else if (!pending_.empty()) {
      info = pending_.front();
    }

    webrtc::scoped_refptr<webrtc::VideoFrameBuffer> buffer;
    const int32_t status = Convert(frame_, &buffer);
    if (status != WEBRTC_VIDEO_CODEC_OK) {
      return status;
    }

    webrtc::VideoFrame decoded =
        webrtc::VideoFrame::Builder()
            .set_video_frame_buffer(buffer)
            .set_rtp_timestamp(info.rtp_timestamp)
            .set_ntp_time_ms(info.ntp_time_ms)
            .set_rotation(info.rotation)
            .set_color_space(info.color_space)
            .build();

    callback_->Decoded(decoded, std::nullopt, std::nullopt);
  }
}

int32_t FFmpegH264Decoder::Convert(
    const AVFrame* decoded,
    webrtc::scoped_refptr<webrtc::VideoFrameBuffer>* buffer) {
  const AVFrame* source = decoded;

  if (decoded->format == hw_pix_fmt_) {
    ffmpeg_->av_frame_unref(sw_frame_);

    const int result = ffmpeg_->av_hwframe_transfer_data(sw_frame_, decoded, 0);
    if (result < 0) {
      return ErrorCode(result);
    }

    source = sw_frame_;
  }

  const int width = decoded->width;
  const int height = decoded->height;
  if (width < 1 || height < 1 || source->width < width ||
      source->height < height) {
    RTC_LOG(LS_WARNING) << "FFmpeg H.264 decoder: frame size "
                        << source->width << "x" << source->height
                        << " does not cover " << width << "x" << height;
    return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
  }

  switch (source->format) {
    case AV_PIX_FMT_NV12: {
      auto nv12 = pool_.CreateNV12Buffer(width, height);
      if (!nv12) {
        return WEBRTC_VIDEO_CODEC_ERROR;
      }

      libyuv::NV12Copy(source->data[0], source->linesize[0], source->data[1],
                       source->linesize[1], nv12->MutableDataY(),
                       nv12->StrideY(), nv12->MutableDataUV(),
                       nv12->StrideUV(), width, height);
      *buffer = nv12;
      return WEBRTC_VIDEO_CODEC_OK;
    }

    case AV_PIX_FMT_YUV420P:
    case AV_PIX_FMT_YUVJ420P: {
      auto i420 = pool_.CreateI420Buffer(width, height);
      if (!i420) {
        return WEBRTC_VIDEO_CODEC_ERROR;
      }

      libyuv::I420Copy(source->data[0], source->linesize[0], source->data[1],
                       source->linesize[1], source->data[2],
                       source->linesize[2], i420->MutableDataY(),
                       i420->StrideY(), i420->MutableDataU(), i420->StrideU(),
                       i420->MutableDataV(), i420->StrideV(), width, height);
      *buffer = i420;
      return WEBRTC_VIDEO_CODEC_OK;
    }

    default:
      RTC_LOG(LS_WARNING) << "FFmpeg H.264 decoder: unsupported pixel format "
                          << source->format;
      return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
  }
}

}  // namespace livekit_ffi
