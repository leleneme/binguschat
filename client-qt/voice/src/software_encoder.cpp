// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "screen_encoder.hpp"

#include "third_party/openh264/src/codec/api/wels/codec_api.h"

#include <memory>
#include <span>
#include <vector>

namespace binguschat::voice {

namespace {

    // Without these OpenH264 compresses a screen by at least 26, which blurs text however much bandwidth
    // there is.
    constexpr int MIN_QP = 18;
    constexpr int MAX_QP = 35;

    constexpr int THREADS = 4;

    struct Destroy {
        void operator()(ISVCEncoder* encoder) const { WelsDestroySVCEncoder(encoder); }
    };

    class OpenH264Encoder final : public ScreenEncoder {
    public:
        explicit OpenH264Encoder(const ScreenEncoderOptions& options)
        {
            const int chroma_width = (options.width + 1) / 2;
            const int chroma_height = (options.height + 1) / 2;
            const size_t luma = static_cast<size_t>(options.width) * static_cast<size_t>(options.height);
            const size_t chroma = static_cast<size_t>(chroma_width) * static_cast<size_t>(chroma_height);
            picture_.resize(luma + 2 * chroma);

            source_.iColorFormat = videoFormatI420;
            source_.iPicWidth = options.width;
            source_.iPicHeight = options.height;
            source_.iStride[0] = options.width;
            source_.iStride[1] = chroma_width;
            source_.iStride[2] = chroma_width;
            source_.pData[0] = picture_.data();
            source_.pData[1] = picture_.data() + luma;
            source_.pData[2] = picture_.data() + luma + chroma;
        }

        bool start(const ScreenEncoderOptions& options)
        {
            ISVCEncoder* encoder = nullptr;

            if (WelsCreateSVCEncoder(&encoder) != 0) {
                return false;
            }

            encoder_.reset(encoder);

            SEncParamExt parameters;
            encoder_->GetDefaultParams(&parameters);

            const int bps = static_cast<int>(options.bps);
            const int max_bps = options.max_bps != 0 ? static_cast<int>(options.max_bps) : UNSPECIFIED_BIT_RATE;

            parameters.iUsageType = SCREEN_CONTENT_REAL_TIME;
            parameters.iPicWidth = options.width;
            parameters.iPicHeight = options.height;
            parameters.fMaxFrameRate = static_cast<float>(options.fps);
            parameters.iRCMode = RC_BITRATE_MODE;
            parameters.iTargetBitrate = bps;
            parameters.iMaxBitrate = max_bps;
            parameters.iMinQp = MIN_QP;
            parameters.iMaxQp = MAX_QP;
            parameters.bEnableFrameSkip = true;
            parameters.uiIntraPeriod = 0;
            parameters.iMultipleThreadIdc = THREADS;

            // Screens cannot use these, and OpenH264 warns about each default it has to change.
            parameters.bEnableAdaptiveQuant = false;
            parameters.bEnableBackgroundDetection = false;
            parameters.eSpsPpsIdStrategy = CONSTANT_ID;

            SSpatialLayerConfig& layer = parameters.sSpatialLayers[0];
            layer.uiProfileIdc = PRO_BASELINE;
            layer.iVideoWidth = options.width;
            layer.iVideoHeight = options.height;
            layer.fFrameRate = parameters.fMaxFrameRate;
            layer.iSpatialBitrate = bps;
            layer.iMaxSpatialBitrate = max_bps;
            layer.sSliceArgument.uiSliceMode = SM_FIXEDSLCNUM_SLICE;
            layer.sSliceArgument.uiSliceNum = THREADS;

            return encoder_->InitializeExt(&parameters) == cmResultSuccess;
        }

        const char* name() const noexcept override { return "OpenH264"; }
        bool hardware() const noexcept override { return false; }
        void destroy() noexcept override { delete this; }

        void set_rates(uint32_t bps, double fps) noexcept override
        {
            SBitrateInfo bitrate {};
            bitrate.iLayer = SPATIAL_LAYER_ALL;
            bitrate.iBitrate = static_cast<int>(bps);
            float rate = static_cast<float>(fps);

            encoder_->SetOption(ENCODER_OPTION_BITRATE, &bitrate);
            encoder_->SetOption(ENCODER_OPTION_FRAME_RATE, &rate);
        }

        bool map(PicturePlanes& planes) noexcept override
        {
            planes = { source_.pData[0], source_.pData[1], source_.pData[2], source_.iStride[0], source_.iStride[1] };

            return true;
        }

        bool encode(bool key, EncodedPacket& packet) noexcept override
        {
            if (key) {
                encoder_->ForceIntraFrame(true);
            }

            SFrameBSInfo info {};

            if (encoder_->EncodeFrame(&source_, &info) != cmResultSuccess) {
                return false;
            }

            packet_.clear();

            if (info.eFrameType != videoFrameTypeSkip) {
                for (const SLayerBSInfo& layer : std::span(info.sLayerInfo, static_cast<size_t>(info.iLayerNum))) {
                    size_t size = 0;

                    for (int i = 0; i < layer.iNalCount; ++i) {
                        size += static_cast<size_t>(layer.pNalLengthInByte[i]);
                    }

                    packet_.insert(packet_.end(), layer.pBsBuf, layer.pBsBuf + size);
                }
            }

            packet = { packet_.data(), packet_.size(), info.eFrameType == videoFrameTypeIDR };

            return true;
        }

    private:
        std::vector<uint8_t> picture_;
        std::vector<uint8_t> packet_;
        SSourcePicture source_ {};
        std::unique_ptr<ISVCEncoder, Destroy> encoder_;
    };

} // namespace

ScreenEncoder* open_software_encoder(const ScreenEncoderOptions& options) noexcept
{
    auto encoder = std::make_unique<OpenH264Encoder>(options);

    return encoder->start(options) ? encoder.release() : nullptr;
}

} // namespace binguschat::voice
