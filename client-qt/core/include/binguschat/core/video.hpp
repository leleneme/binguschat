// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>

// The video frame path (client spec §6, video). Frames never pass through the coordinator: camera
// frames go from the UI straight to the voice engine, and received frames go from the engine to a
// feed that keeps only the newest one.
namespace binguschat::core {

namespace detail {
    class VideoHub;
}

enum class VideoSource {
    CAMERA,
    SCREEN,
};

enum class VideoQuality {
    LOW,
    MEDIUM,
    HIGH,
};

enum class PixelFormat {
    I420,
    NV12,
    // Bytes Y0 U Y1 V.
    YUY2,
    // Bytes U Y0 V Y1.
    UYVY,
    // Bytes B G R A in memory.
    BGRA,
    // Bytes R G B A in memory.
    RGBA,
};

// A captured frame, read only during VideoInput::push. Unused planes are null.
struct VideoFrameView {
    PixelFormat format = PixelFormat::I420;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::array<const std::uint8_t*, 3> planes {};
    std::array<std::int32_t, 3> strides {};

    // Clockwise degrees the frame must be turned to show upright: 0, 90, 180 or 270.
    int rotation = 0;

    // Capture time on a monotonic clock, or 0 for now.
    std::int64_t timestamp_us = 0;
};

// Where the UI pushes camera frames while SetCamera is on, or screen frames while SetScreen is.
// Thread-safe; a push never blocks and never waits on the coordinator. Outlives the voice engine
// safely: pushes then return false.
class VideoInput {
public:
    struct Impl;

    VideoInput(std::shared_ptr<Impl> impl, VideoSource source);
    ~VideoInput();

    VideoInput(const VideoInput&) = delete;
    VideoInput& operator=(const VideoInput&) = delete;

    // False when the frame was not taken: the track is not published, or there is no engine.
    bool push(const VideoFrameView& frame);

private:
    std::shared_ptr<Impl> impl_;
    VideoSource source_;
};

// The bitrate a screen share is sent at unless the user picks one: by the height sent, for 30 fps
// 3000 kbps up to 720p, 5000 up to 1080p, 8000 up to 1440p and 12000 beyond; half at 15 fps and
// one and a half times at 60, at most 12000.
[[nodiscard]] constexpr std::uint32_t automatic_screen_kbps(std::uint32_t height, std::uint32_t fps) noexcept
{
    std::uint32_t base = height <= 720 ? 3000 : height <= 1080 ? 5000 : height <= 1440 ? 8000 : 12000;
    std::uint32_t scaled = fps <= 30 ? base * fps / 30 : base + base * (fps - 30) / 60;

    return scaled < 500 ? 500 : scaled > 12000 ? 12000 : scaled;
}

// A received frame in I420, owning the engine's buffer. Release it soon: decoders reuse a small
// pool of buffers.
class VideoFrame {
public:
    struct Plane {
        const std::uint8_t* data = nullptr;
        std::int32_t stride = 0;
    };

    using Release = void (*)(void* handle);

    VideoFrame(void* handle, Release release, std::array<Plane, 3> planes, std::uint32_t width, std::uint32_t height, int rotation,
        std::int64_t timestamp_us) noexcept;
    ~VideoFrame();

    VideoFrame(const VideoFrame&) = delete;
    VideoFrame& operator=(const VideoFrame&) = delete;

    [[nodiscard]] const Plane& y() const noexcept { return planes_[0]; }
    [[nodiscard]] const Plane& u() const noexcept { return planes_[1]; }
    [[nodiscard]] const Plane& v() const noexcept { return planes_[2]; }
    [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t height() const noexcept { return height_; }
    [[nodiscard]] int rotation() const noexcept { return rotation_; }
    [[nodiscard]] std::int64_t timestamp_us() const noexcept { return timestamp_us_; }

private:
    void* handle_;
    Release release_;
    std::array<Plane, 3> planes_;
    std::uint32_t width_;
    std::uint32_t height_;
    int rotation_;
    std::int64_t timestamp_us_;
};

// The newest frame of one member's camera or screen. Frames arrive only while the track is watched
// (WatchVideo); a feed only holds them. Thread-safe.
class VideoFeed {
public:
    struct Impl;

    explicit VideoFeed(std::shared_ptr<Impl> impl);
    ~VideoFeed();

    VideoFeed(const VideoFeed&) = delete;
    VideoFeed& operator=(const VideoFeed&) = delete;

    // Called from an engine thread when a frame arrives and no notification is pending, so at most
    // once per take(). It must be thread-safe and must not block or call into the core.
    void set_notify(std::function<void()> notify);

    // The newest frame since the last take, or null. Older ones were already released.
    [[nodiscard]] std::unique_ptr<VideoFrame> take();

private:
    friend class detail::VideoHub;

    std::shared_ptr<Impl> impl_;
};

} // namespace binguschat::core
