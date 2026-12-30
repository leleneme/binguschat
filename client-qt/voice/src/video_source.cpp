// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_source.hpp"

#include "api/make_ref_counted.h"
#include "api/video/video_frame.h"
#include "rtc_base/time_utils.h"

#include "libyuv.h"

#include <algorithm>
#include <cmath>

namespace binguschat::voice {

namespace {

    constexpr uint32_t MAX_DIMENSION = 16384;
    constexpr uint32_t MAX_FPS = 120;
    constexpr size_t MAX_LAYERS = 3;

    // The most OpenH264 encodes.
    constexpr uint64_t MAX_PIXELS = 9'437'184;

    struct Size {
        int width = 0;
        int height = 0;
    };

    bool is_turned(int rotation)
    {
        return rotation == 90 || rotation == 270;
    }

    bool valid(const BvFrameInput& frame)
    {
        if (frame.width == 0 || frame.height == 0 || frame.width > MAX_DIMENSION || frame.height > MAX_DIMENSION) {
            return false;
        }

        if (frame.rotation != 0 && frame.rotation != 90 && frame.rotation != 180 && frame.rotation != 270) {
            return false;
        }

        const int64_t width = frame.width;
        const int64_t chroma = (width + 1) / 2;
        int64_t rows[3] = { 0, 0, 0 };

        switch (frame.format) {
        case BV_PIXEL_I420:
            rows[0] = width;
            rows[1] = rows[2] = chroma;
            break;
        case BV_PIXEL_NV12:
            rows[0] = width;
            rows[1] = chroma * 2;
            break;
        case BV_PIXEL_YUY2:
        case BV_PIXEL_UYVY:
            rows[0] = chroma * 4;
            break;
        case BV_PIXEL_BGRA:
        case BV_PIXEL_RGBA:
            rows[0] = width * 4;
            break;
        default:
            return false;
        }

        for (int plane = 0; plane < 3; ++plane) {
            if (rows[plane] != 0 && (!frame.planes[plane] || frame.strides[plane] < rows[plane])) {
                return false;
            }
        }

        return true;
    }

    // The frame's size, shrunk to fit the bounds once upright, and even for the encoders.
    Size target_size(const BvFrameInput& frame, uint32_t max_width, uint32_t max_height)
    {
        const bool turned = is_turned(frame.rotation);
        uint64_t width = turned ? frame.height : frame.width;
        uint64_t height = turned ? frame.width : frame.height;
        const uint64_t wide = max_width ? max_width : MAX_DIMENSION;
        const uint64_t high = max_height ? max_height : MAX_DIMENSION;

        if (width > wide || height > high) {
            if (width * high > height * wide) {
                height = (height * wide + width - 1) / width;
                width = wide;
            } else {
                width = (width * high + height - 1) / height;
                height = high;
            }
        }

        if (width * height > MAX_PIXELS) {
            const double scale = std::sqrt(static_cast<double>(MAX_PIXELS) / static_cast<double>(width * height));
            width = static_cast<uint64_t>(static_cast<double>(width) * scale);
            height = static_cast<uint64_t>(static_cast<double>(height) * scale);
        }

        const auto even = [](uint64_t side) { return static_cast<int>(std::max<uint64_t>(side & ~uint64_t { 1 }, 2)); };
        const Size upright { even(width), even(height) };

        return turned ? Size { upright.height, upright.width } : upright;
    }

    // `buffer` has the frame's size.
    bool convert(const BvFrameInput& frame, webrtc::I420Buffer& buffer)
    {
        const int width = static_cast<int>(frame.width);
        const int height = static_cast<int>(frame.height);
        const uint8_t* const* from = frame.planes;
        const int32_t* stride = frame.strides;

        uint8_t* y = buffer.MutableDataY();
        uint8_t* u = buffer.MutableDataU();
        uint8_t* v = buffer.MutableDataV();
        const int sy = buffer.StrideY();
        const int su = buffer.StrideU();
        const int sv = buffer.StrideV();

        switch (frame.format) {
        case BV_PIXEL_I420:
            return libyuv::I420Copy(from[0], stride[0], from[1], stride[1], from[2], stride[2], y, sy, u, su, v, sv,
                       width, height)
                == 0;
        case BV_PIXEL_NV12:
            return libyuv::NV12ToI420(from[0], stride[0], from[1], stride[1], y, sy, u, su, v, sv, width, height) == 0;
        case BV_PIXEL_YUY2:
            return libyuv::YUY2ToI420(from[0], stride[0], y, sy, u, su, v, sv, width, height) == 0;
        case BV_PIXEL_UYVY:
            return libyuv::UYVYToI420(from[0], stride[0], y, sy, u, su, v, sv, width, height) == 0;
        // libyuv's ARGB is B, G, R, A in memory; its ABGR is R, G, B, A.
        case BV_PIXEL_BGRA:
            return libyuv::ARGBToI420(from[0], stride[0], y, sy, u, su, v, sv, width, height) == 0;
        case BV_PIXEL_RGBA:
            return libyuv::ABGRToI420(from[0], stride[0], y, sy, u, su, v, sv, width, height) == 0;
        }

        return false;
    }

} // namespace

std::optional<VideoOptions> video_options(const BvVideoOptions* options)
{
    if (!options || !options->layers || options->layer_count == 0 || options->layer_count > MAX_LAYERS
        || options->fps == 0 || options->fps > MAX_FPS) {
        return std::nullopt;
    }

    VideoOptions result { options->max_width, options->max_height, options->fps, options->motion,
        { options->layers, options->layers + options->layer_count } };

    for (const BvVideoLayer& layer : result.layers) {
        if (layer.divisor == 0 || layer.kbps == 0) {
            return std::nullopt;
        }
    }

    return result;
}

VideoSource::VideoSource(bool screencast)
    : screencast_(screencast)
{
}

void VideoSource::configure(const VideoOptions& options)
{
    bounds_.store(static_cast<uint64_t>(options.max_width) << 32 | options.max_height);

    // Makes libwebrtc repeat the last frame of a still screen.
    if (screencast_) {
        ProcessConstraints({ 0.0, static_cast<double>(options.fps) });
    }
}

webrtc::scoped_refptr<webrtc::I420Buffer> VideoSource::to_i420(const BvFrameInput& frame)
{
    const uint64_t bounds = bounds_.load();
    const Size target = target_size(frame, static_cast<uint32_t>(bounds >> 32), static_cast<uint32_t>(bounds));
    const int width = static_cast<int>(frame.width);
    const int height = static_cast<int>(frame.height);

    auto result = webrtc::I420Buffer::Create(target.width, target.height);

    if (target.width == width && target.height == height) {
        return convert(frame, *result) ? result : nullptr;
    }

    if (frame.format == BV_PIXEL_I420) {
        const int status = libyuv::I420Scale(frame.planes[0], frame.strides[0], frame.planes[1], frame.strides[1],
            frame.planes[2], frame.strides[2], width, height, result->MutableDataY(), result->StrideY(),
            result->MutableDataU(), result->StrideU(), result->MutableDataV(), result->StrideV(), target.width,
            target.height, libyuv::kFilterBox);

        return status == 0 ? result : nullptr;
    }

    // Pushes can overlap: one that finds the scratch busy uses its own instead of waiting.
    std::unique_lock lock(scratch_mutex_, std::try_to_lock);
    webrtc::scoped_refptr<webrtc::I420Buffer> own;
    auto& full = lock ? scratch_ : own;

    if (!full || full->width() != width || full->height() != height) {
        full = webrtc::I420Buffer::Create(width, height);
    }

    if (!convert(frame, *full)) {
        return nullptr;
    }

    result->ScaleFrom(*full);

    return result;
}

bool VideoSource::push(const BvFrameInput& frame)
{
    if (!valid(frame)) {
        return false;
    }

    auto buffer = to_i420(frame);

    if (!buffer) {
        return false;
    }

    std::lock_guard lock(mutex_);

    last_ = std::move(buffer);
    rotation_ = static_cast<webrtc::VideoRotation>(frame.rotation);

    const int64_t now = webrtc::TimeMicros();
    deliver_last(frame.timestamp_us == 0 ? now : aligner_.TranslateTimestamp(frame.timestamp_us, now));

    return true;
}

void VideoSource::deliver_last(int64_t timestamp_us)
{
    int width = 0;
    int height = 0;
    int crop_width = 0;
    int crop_height = 0;

    if (!broadcaster_.frame_wanted()
        || !adapter_.AdaptFrameResolution(last_->width(), last_->height(), timestamp_us * 1000, &crop_width,
            &crop_height, &width, &height)
        || width <= 0 || height <= 0) {
        return;
    }

    webrtc::scoped_refptr<webrtc::I420Buffer> buffer = last_;

    if (width != last_->width() || height != last_->height()) {
        buffer = webrtc::I420Buffer::Create(width, height);
        buffer->CropAndScaleFrom(*last_, (last_->width() - crop_width) / 2, (last_->height() - crop_height) / 2,
            crop_width, crop_height);
    }

    webrtc::VideoRotation rotation = rotation_;

    if (broadcaster_.wants().rotation_applied && rotation != webrtc::kVideoRotation_0) {
        buffer = webrtc::I420Buffer::Rotate(*buffer, rotation);
        rotation = webrtc::kVideoRotation_0;
    }

    broadcaster_.OnFrame(webrtc::VideoFrame::Builder()
            .set_video_frame_buffer(buffer)
            .set_rotation(rotation)
            .set_timestamp_us(timestamp_us)
            .build());
}

void VideoSource::AddOrUpdateSink(
    webrtc::VideoSinkInterface<webrtc::VideoFrame>* sink, const webrtc::VideoSinkWants& wants)
{
    std::lock_guard lock(mutex_);

    broadcaster_.AddOrUpdateSink(sink, wants);
    adapter_.OnSinkWants(broadcaster_.wants());

    if (std::find(sinks_.begin(), sinks_.end(), sink) == sinks_.end()) {
        sinks_.push_back(sink);

        if (last_) {
            deliver_last(webrtc::TimeMicros());
        }
    }
}

void VideoSource::RemoveSink(webrtc::VideoSinkInterface<webrtc::VideoFrame>* sink)
{
    std::lock_guard lock(mutex_);

    std::erase(sinks_, sink);
    broadcaster_.RemoveSink(sink);
    adapter_.OnSinkWants(broadcaster_.wants());
}

void VideoSource::RequestRefreshFrame()
{
    std::lock_guard lock(mutex_);

    if (last_) {
        deliver_last(webrtc::TimeMicros());
    }
}

void VideoSource::ProcessConstraints(const webrtc::VideoTrackSourceConstraints& constraints)
{
    broadcaster_.ProcessConstraints(constraints);
}

} // namespace binguschat::voice
