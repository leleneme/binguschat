// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_codecs.hpp"

#include "h264_screen_encoder.hpp"

#include "api/video_codecs/video_decoder_factory_template.h"
#include "api/video_codecs/video_decoder_factory_template_dav1d_adapter.h"
#include "api/video_codecs/video_decoder_factory_template_libvpx_vp8_adapter.h"
#include "api/video_codecs/video_decoder_factory_template_libvpx_vp9_adapter.h"
#include "api/video_codecs/video_decoder_factory_template_open_h264_adapter.h"
#include "api/video_codecs/video_encoder_factory_template.h"
#include "api/video_codecs/video_encoder_factory_template_libvpx_vp8_adapter.h"
#include "api/video_codecs/video_encoder_factory_template_open_h264_adapter.h"
#include "api/video_codecs/video_encoder_software_fallback_wrapper.h"
#include "media/engine/simulcast_encoder_adapter.h"

#include <algorithm>
#include <string>

namespace binguschat::voice {

namespace {

    // Simulcast through one encoder per layer where an encoder cannot do it itself.
    class EncoderFactory final : public webrtc::VideoEncoderFactory {
    public:
        explicit EncoderFactory(std::shared_ptr<const std::atomic<bool>> hardware)
            : hardware_(std::move(hardware))
        {
        }

        std::vector<webrtc::SdpVideoFormat> GetSupportedFormats() const override
        {
            return encoders_.GetSupportedFormats();
        }

        std::unique_ptr<webrtc::VideoEncoder> Create(
            const webrtc::Environment& env, const webrtc::SdpVideoFormat& format) override
        {
            auto software = std::make_unique<webrtc::SimulcastEncoderAdapter>(env, &encoders_, nullptr, format);

            // Falls back for the camera, and when the screen's encoder fails in a call.
            if (format.name == "H264") {
                return webrtc::CreateVideoEncoderSoftwareFallbackWrapper(
                    env, std::move(software), create_h264_screen_encoder(format, hardware_), false);
            }

            return software;
        }

    private:
        webrtc::VideoEncoderFactoryTemplate<webrtc::OpenH264EncoderTemplateAdapter,
            webrtc::LibvpxVp8EncoderTemplateAdapter>
            encoders_;
        std::shared_ptr<const std::atomic<bool>> hardware_;
    };

    int send_rank(const webrtc::RtpCodecCapability& codec)
    {
        if (codec.name == "H264") {
            const auto mode = codec.parameters.find("packetization-mode");
            const auto profile = codec.parameters.find("profile-level-id");

            if (mode == codec.parameters.end() || mode->second != "1" || profile == codec.parameters.end()) {
                return 2;
            }

            // Constrained baseline, which everything decodes.
            return profile->second.starts_with("42e0") ? 0 : 1;
        }

        if (codec.name == "VP8") {
            return 3;
        }

        return codec.name == "rtx" || codec.name == "red" || codec.name == "ulpfec" ? 4 : -1;
    }

} // namespace

std::unique_ptr<webrtc::VideoEncoderFactory> create_video_encoder_factory(
    std::shared_ptr<const std::atomic<bool>> hardware)
{
    return std::make_unique<EncoderFactory>(std::move(hardware));
}

std::unique_ptr<webrtc::VideoDecoderFactory> create_video_decoder_factory()
{
    return std::make_unique<webrtc::VideoDecoderFactoryTemplate<webrtc::OpenH264DecoderTemplateAdapter,
        webrtc::LibvpxVp8DecoderTemplateAdapter, webrtc::LibvpxVp9DecoderTemplateAdapter,
        webrtc::Dav1dDecoderTemplateAdapter>>();
}

std::vector<webrtc::RtpCodecCapability> video_send_codecs(webrtc::PeerConnectionFactoryInterface& factory)
{
    auto codecs = factory.GetRtpSenderCapabilities(webrtc::MediaType::VIDEO).codecs;

    std::erase_if(codecs, [](const auto& codec) { return send_rank(codec) < 0; });
    std::stable_sort(codecs.begin(), codecs.end(),
        [](const auto& left, const auto& right) { return send_rank(left) < send_rank(right); });

    return codecs;
}

} // namespace binguschat::voice
