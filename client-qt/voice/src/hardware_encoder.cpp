// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "screen_encoder.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
}

#include <algorithm>
#include <chrono>
#include <climits>
#include <memory>
#include <span>

namespace binguschat::voice {

namespace {

    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;

    struct Option {
        const char* name;
        const char* value;
    };

    constexpr Option NVENC_OPTIONS[] = {
        { "profile", "baseline" },
        { "preset", "p2" },
        { "tune", "ll" },
        { "rc", "vbr" }, // constant bitrate pads a still screen up to the full rate
        { "multipass", "qres" },
        { "qmin", "18" },
        { "qmax", "40" },
        { "zerolatency", "1" },
        { "delay", "0" },
        { "forced-idr", "1" },
    };

    constexpr Option VAAPI_OPTIONS[] = {
        { "profile", "constrained_baseline" },
        { "coder", "cavlc" },
        { "rc_mode", "VBR" },
        { "qmin", "18" },
        { "qmax", "40" },
        { "async_depth", "1" },
    };

    struct Backend {
        const char* name;
        AVHWDeviceType device; // NONE: the encoder takes frames in system memory
        std::span<const Option> options;
    };

    // In the order they are tried.
    constexpr Backend BACKENDS[] = {
        { "h264_nvenc", AV_HWDEVICE_TYPE_NONE, NVENC_OPTIONS },
        { "h264_vaapi", AV_HWDEVICE_TYPE_VAAPI, VAAPI_OPTIONS },
    };

    // The rate control buffer, in seconds at the target bitrate.
    constexpr double BUFFER_SECONDS = 0.2;

    // A change of bitrate costs a key frame, so the applied one follows the target in steps.
    constexpr double LOWER_BELOW = 0.85;
    constexpr double RAISE_ABOVE = 1.3;
    constexpr auto LOWER_AFTER = 1s;
    constexpr auto RAISE_AFTER = 3s;

    // The least the encoder is set to. Under a lower target libwebrtc drops frames, which leaves the
    // others readable and needs no key frames.
    constexpr uint32_t LEAST_BITS_PER_PIXEL = 1; // each second

    bool rate_change_due(uint32_t target, uint32_t applied, uint32_t maximum, Clock::duration since, bool key_due)
    {
        if (target == applied) {
            return false;
        }

        // A key frame that comes anyway takes the change for free.
        if (key_due) {
            return true;
        }

        if (target < applied * LOWER_BELOW) {
            return since >= LOWER_AFTER;
        }

        // The last step up to the stream's maximum may be a small one.
        const bool at_maximum = target > applied && maximum != 0 && target >= maximum;

        return (target > applied * RAISE_ABOVE || at_maximum) && since >= RAISE_AFTER;
    }

    struct Free {
        void operator()(AVCodecContext* context) const { avcodec_free_context(&context); }
        void operator()(AVFrame* frame) const { av_frame_free(&frame); }
        void operator()(AVPacket* packet) const { av_packet_free(&packet); }
        void operator()(AVBufferRef* buffer) const { av_buffer_unref(&buffer); }
    };

    template <typename T>
    using Owned = std::unique_ptr<T, Free>;

    void set_context_rates(AVCodecContext& context, uint32_t bps)
    {
        context.bit_rate = bps;
        context.rc_max_rate = bps;
        context.rc_buffer_size = static_cast<int>(std::min<double>(bps * BUFFER_SECONDS, INT_MAX));
    }

    class FfmpegEncoder final : public ScreenEncoder {
    public:
        FfmpegEncoder(const Backend& backend, const ScreenEncoderOptions& options)
            : backend_(backend)
            , width_(options.width)
            , height_(options.height)
            , fps_(options.fps)
            , maximum_(options.max_bps)
        {
            set_rates(options.bps, options.fps);
        }

        bool start()
        {
            frame_.reset(av_frame_alloc());
            packet_.reset(av_packet_alloc());

            if (!frame_ || !packet_) {
                return false;
            }

            frame_->format = AV_PIX_FMT_NV12;
            frame_->width = width_;
            frame_->height = height_;

            if (av_frame_get_buffer(frame_.get(), 0) < 0) {
                return false;
            }

            if (backend_.device != AV_HWDEVICE_TYPE_NONE && !create_surfaces()) {
                return false;
            }

            return open_context();
        }

        const char* name() const noexcept override { return backend_.name; }
        bool hardware() const noexcept override { return true; }
        void destroy() noexcept override { delete this; }

        // Each change costs a key frame, so a small one may never be applied.
        void set_rates(uint32_t bps, double) noexcept override
        {
            const uint32_t least = static_cast<uint32_t>(width_ * height_) * LEAST_BITS_PER_PIXEL;

            target_ = std::max(bps, maximum_ != 0 ? std::min(least, maximum_) : least);
        }

        bool map(PicturePlanes& planes) noexcept override
        {
            if (av_frame_make_writable(frame_.get()) < 0) {
                return false;
            }

            planes = { frame_->data[0], frame_->data[1], nullptr, frame_->linesize[0], frame_->linesize[1] };

            return true;
        }

        bool encode(bool key, EncodedPacket& packet) noexcept override
        {
            if (rate_change_due(target_, applied_, maximum_, Clock::now() - applied_at_, key || pts_ == 0)
                && !apply_bitrate()) {
                return false;
            }

            AVFrame* input = frame_.get();

            if (surfaces_) {
                av_frame_unref(surface_.get());

                if (av_hwframe_get_buffer(surfaces_.get(), surface_.get(), 0) < 0
                    || av_hwframe_transfer_data(surface_.get(), frame_.get(), 0) < 0) {
                    return false;
                }

                input = surface_.get();
            }

            input->pts = pts_++;
            input->pict_type = key ? AV_PICTURE_TYPE_I : AV_PICTURE_TYPE_NONE;

            if (avcodec_send_frame(context_.get(), input) < 0
                || avcodec_receive_packet(context_.get(), packet_.get()) < 0) {
                return false;
            }

            packet = { packet_->data, static_cast<size_t>(packet_->size), (packet_->flags & AV_PKT_FLAG_KEY) != 0 };

            return true;
        }

    private:
        bool create_surfaces()
        {
            AVBufferRef* device = nullptr;

            if (av_hwdevice_ctx_create(&device, backend_.device, nullptr, nullptr, 0) < 0) {
                return false;
            }

            // The frames context keeps its own reference to the device.
            const Owned<AVBufferRef> owned(device);
            surfaces_.reset(av_hwframe_ctx_alloc(device));
            surface_.reset(av_frame_alloc());

            if (!surfaces_ || !surface_) {
                return false;
            }

            auto* frames = reinterpret_cast<AVHWFramesContext*>(surfaces_->data);
            frames->format = AV_PIX_FMT_VAAPI;
            frames->sw_format = AV_PIX_FMT_NV12;
            frames->width = width_;
            frames->height = height_;
            frames->initial_pool_size = 8;

            return av_hwframe_ctx_init(surfaces_.get()) >= 0;
        }

        bool open_context()
        {
            const AVCodec* codec = avcodec_find_encoder_by_name(backend_.name);
            Owned<AVCodecContext> context(codec ? avcodec_alloc_context3(codec) : nullptr);

            if (!context) {
                return false;
            }

            context->width = width_;
            context->height = height_;
            context->pix_fmt = AV_PIX_FMT_NV12;
            context->time_base = { 1, fps_ };
            context->framerate = { fps_, 1 };
            context->gop_size = INT_MAX;
            context->max_b_frames = 0;
            context->flags |= AV_CODEC_FLAG_LOW_DELAY;
            set_context_rates(*context, target_);

            if (surfaces_) {
                context->pix_fmt = AV_PIX_FMT_VAAPI;
                context->hw_frames_ctx = av_buffer_ref(surfaces_.get());

                if (!context->hw_frames_ctx) {
                    return false;
                }
            }

            AVDictionary* options = nullptr;

            for (const Option& option : backend_.options) {
                av_dict_set(&options, option.name, option.value, 0);
            }

            const int result = avcodec_open2(context.get(), codec, &options);
            av_dict_free(&options);

            if (result < 0) {
                return false;
            }

            context_ = std::move(context);
            applied_ = target_;
            applied_at_ = Clock::now();

            return true;
        }

        bool apply_bitrate()
        {
            // VA-API reads the rates only when it opens.
            if (surfaces_) {
                return open_context();
            }

            set_context_rates(*context_, target_);
            applied_ = target_;
            applied_at_ = Clock::now();

            return true;
        }

        const Backend& backend_;
        const int width_;
        const int height_;
        const int fps_;

        const uint32_t maximum_;
        uint32_t target_ = 0;
        uint32_t applied_ = 0;
        Clock::time_point applied_at_;
        int64_t pts_ = 0;

        Owned<AVBufferRef> surfaces_;
        Owned<AVFrame> surface_;
        Owned<AVFrame> frame_;
        Owned<AVPacket> packet_;
        Owned<AVCodecContext> context_;
    };

} // namespace

ScreenEncoder* open_hardware_encoder(const ScreenEncoderOptions& options) noexcept
{
    for (const Backend& backend : BACKENDS) {
        auto encoder = std::make_unique<FfmpegEncoder>(backend, options);

        if (encoder->start()) {
            return encoder.release();
        }
    }

    return nullptr;
}

} // namespace binguschat::voice
