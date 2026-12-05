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

// Where the frames meet the voice engine, outside the coordinator: the camera input, which pushes to
// whichever engine is attached, and the feeds that received frames are delivered to.
namespace binguschat::core::detail {

class VoiceEngine;

class VideoHub {
public:
    VideoHub();

    VideoHub(const VideoHub&) = delete;
    VideoHub& operator=(const VideoHub&) = delete;

    [[nodiscard]] std::shared_ptr<VideoInput> camera_input() const;
    [[nodiscard]] std::shared_ptr<VideoInput> screen_input() const;

    // The feed of a track, the same one for as long as someone holds it.
    [[nodiscard]] std::shared_ptr<VideoFeed> feed(const std::string& identity, VideoSource source);

    // Pushes go to `engine` until detach(), which waits for the pushes still running. Detach before
    // destroying the engine.
    void attach(VoiceEngine& engine);
    void detach();

    // From an engine thread. A frame nobody holds a feed for is released at once.
    void deliver(std::string_view identity, VideoSource source, std::unique_ptr<VideoFrame> frame);

private:
    struct Hash {
        using is_transparent = void;

        std::size_t operator()(std::string_view text) const noexcept { return std::hash<std::string_view> { }(text); }
    };

    using Feeds = std::array<std::weak_ptr<VideoFeed>, 2>;

    std::shared_ptr<VideoInput::Impl> input_impl_;
    std::shared_ptr<VideoInput> input_;
    std::shared_ptr<VideoInput> screen_input_;

    std::mutex mutex_;
    std::unordered_map<std::string, Feeds, Hash, std::equal_to<>> feeds_;
};

} // namespace binguschat::core::detail
