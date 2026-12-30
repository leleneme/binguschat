// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat_voice.h"

#include "api/video/video_frame.h"
#include "api/video/video_sink_interface.h"

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

namespace binguschat::voice {

// What one receiving section decodes, handed to the frame callback.
class VideoSink final : public webrtc::VideoSinkInterface<webrtc::VideoFrame> {
public:
    struct State {
        std::string track;

        // Upright; 0 until a frame arrived.
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // `resized` is called on a decoder thread when the size changes.
    VideoSink(BvFrameCallback callback, void* user, std::function<void()> resized);

    // The track now received, or empty for none; true when it is another one. No callback for the previous
    // one runs after this.
    bool set_track(const std::string& track);
    State state() const;

    void OnFrame(const webrtc::VideoFrame& frame) override;

private:
    const BvFrameCallback callback_;
    void* const user_;
    const std::function<void()> resized_;

    mutable std::mutex mutex_;
    State state_;
};

} // namespace binguschat::voice
