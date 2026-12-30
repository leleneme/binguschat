// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat/core/video.hpp"

#include <array>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

// Where frames meet the UI, outside the coordinator: the camera and screen inputs, and the feeds
// that received frames are delivered to.
namespace binguschat::core::detail {

namespace media {
    class MediaEngine;
}

class VideoHub {
public:
    VideoHub();

    VideoHub(const VideoHub&) = delete;
    VideoHub& operator=(const VideoHub&) = delete;

    [[nodiscard]] std::shared_ptr<VideoInput> camera_input() const;
    [[nodiscard]] std::shared_ptr<VideoInput> screen_input() const;

    // Where pushed frames go. detach() waits for pushes under way, after which the engine can go.
    void attach(media::MediaEngine& engine);
    void detach();

    // The feed of a track, the same one for as long as someone holds it.
    [[nodiscard]] std::shared_ptr<VideoFeed> feed(const std::string& identity, VideoSource source);

    // Frames are taken from start() to stop(), which releases those still held.
    void start();
    void stop();

    // Whose video the engine's track `track` is, until unbind().
    void bind(const std::string& track, const std::string& identity, VideoSource source);
    void unbind(const std::string& track);

    // From an engine thread. A frame of a track not bound yet is kept, the newest one; one nobody
    // holds a feed for is released at once.
    void deliver(std::string_view track, std::unique_ptr<VideoFrame> frame);

private:
    struct Hash {
        using is_transparent = void;

        std::size_t operator()(std::string_view text) const noexcept { return std::hash<std::string_view> { }(text); }
    };

    struct Source {
        std::string identity;
        VideoSource source = VideoSource::CAMERA;
    };

    using Feeds = std::array<std::weak_ptr<VideoFeed>, 2>;
    using Unbound = std::vector<std::pair<std::string, std::unique_ptr<VideoFrame>>>;
    using Notify = std::shared_ptr<const std::function<void()>>;

    // With mutex_ held. The caller releases it before calling the result and dropping `frame`.
    [[nodiscard]] Notify put(const Source& source, std::shared_ptr<VideoFeed>& feed, std::unique_ptr<VideoFrame>& frame);

    [[nodiscard]] Unbound::iterator find_unbound(std::string_view track);

    std::shared_ptr<VideoInput::Impl> input_impl_;
    std::shared_ptr<VideoInput> camera_input_;
    std::shared_ptr<VideoInput> screen_input_;

    std::mutex mutex_;
    bool started_ = false;
    std::unordered_map<std::string, Feeds, Hash, std::equal_to<>> feeds_;
    std::unordered_map<std::string, Source, Hash, std::equal_to<>> tracks_;

    // The newest frame of each track not bound yet, oldest track first.
    Unbound unbound_;
};

} // namespace binguschat::core::detail
