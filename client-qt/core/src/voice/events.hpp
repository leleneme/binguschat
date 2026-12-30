// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat/core/core.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

// What a call reports to the coordinator.
namespace binguschat::core::detail::voice {

struct Connected { };

// The connection is interrupted and may recover by itself.
struct Reconnecting { };

struct Reconnected { };

// The call's connection is over. `reason` is a short code.
struct Disconnected {
    std::string reason;
};

struct Speakers {
    std::vector<std::string> identities;
};

struct Level {
    float level = 0;
};

// A video track of another participant: new, or changed. Sizes are 0 when unknown.
struct TrackPublished {
    std::string identity;
    VideoSource source = VideoSource::CAMERA;
    bool muted = false;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

struct TrackUnpublished {
    std::string identity;
    VideoSource source = VideoSource::CAMERA;
};

// A camera or screen of the user's was published, or is no longer.
struct LocalVideo {
    VideoSource source = VideoSource::CAMERA;
    bool live = false;
};

// The engine's track `track` carries this video.
struct VideoStream {
    std::string track;
    std::string identity;
    VideoSource source = VideoSource::CAMERA;
};

struct VideoStreamEnded {
    std::string track;
};

struct Error {
    std::string code;
    std::string message;

    // Set when a video of the user's could not be sent, and is no longer wanted.
    std::optional<VideoSource> source = std::nullopt;

    // Set when the screen's sound could not be sent, and is no longer wanted.
    bool screen_audio = false;
};

using Event = std::variant<Connected, Reconnecting, Reconnected, Disconnected, Speakers, Level, TrackPublished, TrackUnpublished, LocalVideo, VideoStream, VideoStreamEnded, Error>;

} // namespace binguschat::core::detail::voice
