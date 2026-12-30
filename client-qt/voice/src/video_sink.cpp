// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_sink.hpp"

#include "api/scoped_refptr.h"
#include "api/video/video_frame_buffer.h"

#include <utility>

struct BvFrame {
    webrtc::scoped_refptr<const webrtc::I420BufferInterface> buffer;
    int32_t rotation = 0;
    int64_t timestamp_us = 0;
};

namespace binguschat::voice {

VideoSink::VideoSink(BvFrameCallback callback, void* user, std::function<void()> resized)
    : callback_(callback)
    , user_(user)
    , resized_(std::move(resized))
{
}

bool VideoSink::set_track(const std::string& track)
{
    std::lock_guard lock(mutex_);

    if (state_.track == track) {
        return false;
    }

    state_ = { track, 0, 0 };

    return true;
}

VideoSink::State VideoSink::state() const
{
    std::lock_guard lock(mutex_);

    return state_;
}

void VideoSink::OnFrame(const webrtc::VideoFrame& frame)
{
    const bool turned = frame.rotation() == webrtc::kVideoRotation_90 || frame.rotation() == webrtc::kVideoRotation_270;
    const auto width = static_cast<uint32_t>(turned ? frame.height() : frame.width());
    const auto height = static_cast<uint32_t>(turned ? frame.width() : frame.height());

    // A sender that stops its camera ends with a tiny black frame.
    if (width <= 2 || height <= 2) {
        return;
    }

    bool changed = false;

    {
        std::lock_guard lock(mutex_);

        if (state_.track.empty()) {
            return;
        }

        webrtc::scoped_refptr<const webrtc::I420BufferInterface> buffer = frame.video_frame_buffer()->ToI420();

        if (!buffer) {
            return;
        }

        changed = state_.width != width || state_.height != height;
        state_.width = width;
        state_.height = height;

        callback_(user_, state_.track.c_str(),
            new BvFrame { std::move(buffer), static_cast<int32_t>(frame.rotation()), frame.timestamp_us() });
    }

    if (changed) {
        resized_();
    }
}

} // namespace binguschat::voice

extern "C" {

BvFramePlanes bv_frame_planes(const BvFrame* frame)
{
    const auto& buffer = *frame->buffer;

    return { buffer.DataY(), buffer.DataU(), buffer.DataV(), buffer.StrideY(), buffer.StrideU(), buffer.StrideV(),
        static_cast<uint32_t>(buffer.width()), static_cast<uint32_t>(buffer.height()), frame->rotation,
        frame->timestamp_us };
}

void bv_frame_free(BvFrame* frame)
{
    delete frame;
}

} // extern "C"
