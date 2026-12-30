// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "h264_screen_encoder.hpp"

#include "log.hpp"
#include "screen_encoder.hpp"

#include "api/video/encoded_image.h"
#include "api/video/video_frame.h"
#include "common_video/h264/h264_bitstream_parser.h"
#include "modules/video_coding/codecs/h264/include/h264.h"
#include "modules/video_coding/include/video_codec_interface.h"
#include "modules/video_coding/include/video_error_codes.h"

#include "libyuv.h"

#include <span>
#include <string>
#include <utility>

namespace binguschat::voice {

namespace {

    struct Destroy {
        void operator()(ScreenEncoder* encoder) const { encoder->destroy(); }
    };

    bool fill(const PicturePlanes& to, const webrtc::VideoFrame& frame, int width, int height)
    {
        auto buffer = frame.video_frame_buffer();

        if (buffer->width() != width || buffer->height() != height) {
            buffer = buffer->Scale(width, height);
        }

        if (!buffer) {
            return false;
        }

        const auto from = buffer->ToI420();

        if (!from) {
            return false;
        }

        if (to.v == nullptr) {
            return libyuv::I420ToNV12(from->DataY(), from->StrideY(), from->DataU(), from->StrideU(), from->DataV(),
                       from->StrideV(), to.y, to.y_stride, to.u, to.uv_stride, width, height)
                == 0;
        }

        return libyuv::I420Copy(from->DataY(), from->StrideY(), from->DataU(), from->StrideU(), from->DataV(),
                   from->StrideV(), to.y, to.y_stride, to.u, to.uv_stride, to.v, to.uv_stride, width, height)
            == 0;
    }

    class H264ScreenEncoder final : public webrtc::VideoEncoder {
    public:
        H264ScreenEncoder(const webrtc::SdpVideoFormat& format, std::shared_ptr<const std::atomic<bool>> hardware)
            : packetization_(webrtc::H264EncoderSettings::Parse(format).packetization_mode)
            , hardware_(std::move(hardware))
        {
        }

        int InitEncode(const webrtc::VideoCodec* codec, const Settings&) override
        {
            Release();

            if (codec->mode != webrtc::VideoCodecMode::kScreensharing) {
                return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
            }

            // Single NAL unit packets would need the size of the slices limited.
            if (codec->numberOfSimulcastStreams > 1
                || packetization_ != webrtc::H264PacketizationMode::NonInterleaved) {
                log(BV_LOG_WARNING, "screen: simulcast or single NAL unit packets, encoding with libwebrtc in software");

                return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
            }

            width_ = codec->width;
            height_ = codec->height;

            options_ = { .width = width_,
                .height = height_,
                .fps = static_cast<int>(codec->maxFramerate),
                .bps = codec->startBitrate * 1000,
                .max_bps = codec->maxBitrate * 1000,
                .log = &log };

            if (!open()) {
                return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
            }

            paused_ = false;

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

            if (hardware_->load(std::memory_order_relaxed) != opened_with_hardware_ && !open()) {
                return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
            }

            key_wanted_ = key_wanted_ || type == webrtc::VideoFrameType::kVideoFrameKey;

            PicturePlanes planes;
            EncodedPacket packet;

            if (!encoder_->map(planes) || !fill(planes, frame, width_, height_)
                || !encoder_->encode(key_wanted_, packet)) {
                const std::string failed
                    = std::string("screen: ") + encoder_->name() + " failed, encoding with libwebrtc in software";
                log(BV_LOG_WARNING, failed.c_str());

                return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
            }

            if (packet.size == 0) {
                return WEBRTC_VIDEO_CODEC_NO_OUTPUT;
            }

            key_wanted_ = false;
            deliver(packet, frame);

            return WEBRTC_VIDEO_CODEC_OK;
        }

        void SetRates(const RateControlParameters& parameters) override
        {
            // Not the adjusted `bitrate`: hardware keeps to the target, and every change costs it a key frame.
            const uint32_t bps = parameters.target_bitrate.get_sum_bps();

            if (bps != 0 && encoder_) {
                encoder_->set_rates(bps, parameters.framerate_fps);
                options_.bps = bps;
                key_wanted_ = key_wanted_ || paused_;
            }

            paused_ = bps == 0;
        }

        EncoderInfo GetEncoderInfo() const override
        {
            EncoderInfo info;
            info.implementation_name = encoder_ ? encoder_->name() : "screen";
            info.is_hardware_accelerated = encoder_ && encoder_->hardware();
            info.supports_native_handle = false;
            info.requested_resolution_alignment = 2;
            info.scaling_settings = ScalingSettings::kOff;
            info.preferred_pixel_formats = { webrtc::VideoFrameBuffer::Type::kI420 };

            return info;
        }

    private:
        // With what `hardware_` says now. False when only the fallback is left.
        bool open()
        {
            encoder_.reset();
            opened_with_hardware_ = hardware_->load(std::memory_order_relaxed);

#ifdef BINGUSCHAT_HARDWARE_VIDEO
            if (opened_with_hardware_) {
                encoder_.reset(open_hardware_encoder(options_));
            } else {
                log(BV_LOG_INFO, "screen: hardware encoding is turned off");
            }
#else
            log(BV_LOG_INFO, "screen: built without hardware encoding");
#endif

            if (!encoder_) {
                encoder_.reset(open_software_encoder(options_));
            }

            if (!encoder_) {
                log(BV_LOG_WARNING, "screen: OpenH264 did not open, encoding with libwebrtc in software");

                return false;
            }

            const std::string chosen = std::string("screen: encoding with ") + encoder_->name()
                + (encoder_->hardware() ? " (hardware), " : " (software), ") + std::to_string(width_) + "x"
                + std::to_string(height_) + " at " + std::to_string(options_.fps) + " fps, up to "
                + std::to_string(options_.max_bps / 1000) + " kbps";
            log(BV_LOG_INFO, chosen.c_str());

            key_wanted_ = true;

            return true;
        }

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
        std::unique_ptr<ScreenEncoder, Destroy> encoder_;
        int width_ = 0;
        int height_ = 0;
        ScreenEncoderOptions options_;
        const std::shared_ptr<const std::atomic<bool>> hardware_;
        bool opened_with_hardware_ = false;
        bool paused_ = false;
        bool key_wanted_ = true;
    };

} // namespace

std::unique_ptr<webrtc::VideoEncoder> create_h264_screen_encoder(
    const webrtc::SdpVideoFormat& format, std::shared_ptr<const std::atomic<bool>> hardware)
{
    return std::make_unique<H264ScreenEncoder>(format, std::move(hardware));
}

} // namespace binguschat::voice
