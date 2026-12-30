// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "h264_hardware_encoder.hpp"

#include "hardware_encoder.hpp"

#include "api/video/encoded_image.h"
#include "api/video/video_frame.h"
#include "common_video/h264/h264_bitstream_parser.h"
#include "modules/video_coding/codecs/h264/include/h264.h"
#include "modules/video_coding/include/video_codec_interface.h"
#include "modules/video_coding/include/video_error_codes.h"
#include "rtc_base/logging.h"

#include "libyuv.h"

#include <span>
#include <string>

namespace binguschat::voice {

namespace {

    struct Destroy {
        void operator()(HardwareEncoder* encoder) const { encoder->destroy(); }
    };

    bool fill(const Nv12Planes& to, const webrtc::VideoFrame& frame, int width, int height)
    {
        auto buffer = frame.video_frame_buffer();

        if (buffer->width() != width || buffer->height() != height) {
            buffer = buffer->Scale(width, height);
        }

        if (!buffer) {
            return false;
        }

        if (buffer->type() == webrtc::VideoFrameBuffer::Type::kNV12) {
            const webrtc::NV12BufferInterface* from = buffer->GetNV12();

            return libyuv::NV12Copy(from->DataY(), from->StrideY(), from->DataUV(), from->StrideUV(), to.y, to.y_stride,
                       to.uv, to.uv_stride, width, height)
                == 0;
        }

        const auto from = buffer->ToI420();

        return from
            && libyuv::I420ToNV12(from->DataY(), from->StrideY(), from->DataU(), from->StrideU(), from->DataV(),
                   from->StrideV(), to.y, to.y_stride, to.uv, to.uv_stride, width, height)
            == 0;
    }

    class H264HardwareEncoder final : public webrtc::VideoEncoder {
    public:
        explicit H264HardwareEncoder(const webrtc::SdpVideoFormat& format)
            : packetization_(webrtc::H264EncoderSettings::Parse(format).packetization_mode)
        {
        }

        int InitEncode(const webrtc::VideoCodec* codec, const Settings&) override
        {
            Release();

            // Single NAL unit packets would need the size of the slices limited.
            if (codec->mode != webrtc::VideoCodecMode::kScreensharing || codec->numberOfSimulcastStreams > 1
                || packetization_ != webrtc::H264PacketizationMode::NonInterleaved) {
                return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
            }

            width_ = codec->width;
            height_ = codec->height;
            encoder_.reset(open_hardware_encoder(width_, height_, static_cast<int>(codec->maxFramerate),
                codec->startBitrate * 1000, codec->maxBitrate * 1000));

            if (!encoder_) {
                RTC_LOG(LS_WARNING) << "no hardware H.264 encoder for " << width_ << "x" << height_
                                    << ", encoding in software";

                return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
            }

            paused_ = false;
            key_wanted_ = true;

            return WEBRTC_VIDEO_CODEC_OK;
        }

        int32_t RegisterEncodeCompleteCallback(webrtc::EncodedImageCallback* callback) override
        {
            callback_ = callback;

            return WEBRTC_VIDEO_CODEC_OK;
        }

        int32_t Release() override
        {
            encoder_.reset();

            return WEBRTC_VIDEO_CODEC_OK;
        }

        int32_t Encode(const webrtc::VideoFrame& frame, const std::vector<webrtc::VideoFrameType>* types) override
        {
            if (!encoder_ || !callback_) {
                return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
            }

            const auto type = types && !types->empty() ? types->front() : webrtc::VideoFrameType::kVideoFrameDelta;

            if (paused_ || type == webrtc::VideoFrameType::kEmptyFrame) {
                return WEBRTC_VIDEO_CODEC_NO_OUTPUT;
            }

            key_wanted_ = key_wanted_ || type == webrtc::VideoFrameType::kVideoFrameKey;

            Nv12Planes planes;
            EncodedPacket packet;

            if (!encoder_->map(planes) || !fill(planes, frame, width_, height_)
                || !encoder_->encode(key_wanted_, packet)) {
                RTC_LOG(LS_WARNING) << encoder_->name() << " failed, encoding in software";

                return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
            }

            key_wanted_ = false;
            deliver(packet, frame);

            return WEBRTC_VIDEO_CODEC_OK;
        }

        void SetRates(const RateControlParameters& parameters) override
        {
            // Not the adjusted `bitrate`: the hardware keeps to the target, and every change costs a key frame.
            const uint32_t bps = parameters.target_bitrate.get_sum_bps();

            if (bps != 0 && encoder_) {
                encoder_->set_bitrate(bps);
                key_wanted_ = key_wanted_ || paused_;
            }

            paused_ = bps == 0;
        }

        EncoderInfo GetEncoderInfo() const override
        {
            EncoderInfo info;
            info.implementation_name = std::string("FFmpeg ") + (encoder_ ? encoder_->name() : "hardware");
            info.is_hardware_accelerated = true;
            info.supports_native_handle = false;
            info.requested_resolution_alignment = 2;
            info.scaling_settings = ScalingSettings::kOff;
            info.preferred_pixel_formats
                = { webrtc::VideoFrameBuffer::Type::kI420, webrtc::VideoFrameBuffer::Type::kNV12 };

            return info;
        }

    private:
        void deliver(const EncodedPacket& packet, const webrtc::VideoFrame& frame)
        {
            webrtc::EncodedImage image;
            image.SetEncodedData(webrtc::EncodedImageBuffer::Create(packet.data, packet.size));
            image._encodedWidth = static_cast<uint32_t>(width_);
            image._encodedHeight = static_cast<uint32_t>(height_);
            image._frameType
                = packet.key ? webrtc::VideoFrameType::kVideoFrameKey : webrtc::VideoFrameType::kVideoFrameDelta;
            image.SetRtpTimestamp(frame.rtp_timestamp());
            image.SetColorSpace(frame.color_space());
            image.capture_time_ms_ = frame.render_time_ms();
            image.ntp_time_ms_ = frame.ntp_time_ms();
            image.rotation_ = frame.rotation();
            image.content_type_ = webrtc::VideoContentType::SCREENSHARE;

            parser_.ParseBitstream(std::span<const uint8_t>(packet.data, packet.size));
            image.qp_ = parser_.GetLastSliceQp().value_or(-1);

            webrtc::CodecSpecificInfo specific;
            specific.codecType = webrtc::kVideoCodecH264;
            specific.codecSpecific.H264.packetization_mode = packetization_;
            specific.codecSpecific.H264.temporal_idx = webrtc::kNoTemporalIdx;
            specific.codecSpecific.H264.base_layer_sync = false;
            specific.codecSpecific.H264.idr_frame = packet.key;

            callback_->OnEncodedImage(image, &specific);
        }

        const webrtc::H264PacketizationMode packetization_;
        webrtc::EncodedImageCallback* callback_ = nullptr;
        webrtc::H264BitstreamParser parser_;
        std::unique_ptr<HardwareEncoder, Destroy> encoder_;
        int width_ = 0;
        int height_ = 0;
        bool paused_ = false;
        bool key_wanted_ = true;
    };

} // namespace

std::unique_ptr<webrtc::VideoEncoder> create_h264_hardware_encoder(const webrtc::SdpVideoFormat& format)
{
    return std::make_unique<H264HardwareEncoder>(format);
}

} // namespace binguschat::voice
