// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat/core/core.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// The voice engine (voice client spec §1): the C++ side of the binguschat_voice C API. Commands
// return at once; what the engine reports comes back through the sink, which runs on an engine
// thread and only hands the event over.
namespace binguschat::core::detail::voice {

struct Connected { };

struct Reconnecting { };

struct Reconnected { };

// `reason` is the engine's short code ("client" after disconnect()).
struct Disconnected {
    std::string reason;
};

struct Speakers {
    std::vector<std::string> identities;
};

struct Level {
    float level = 0;
};

// `request` is the device command answered, 0 for none.
struct Devices {
    std::uint64_t request = 0;
    AudioKind kind = AudioKind::INPUT;
    std::vector<std::string> names;
    std::optional<std::string> current;
};

// A video track of the local or a remote participant, as published. Sizes are 0 when unknown.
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

struct TrackMuted {
    std::string identity;
    VideoSource source = VideoSource::CAMERA;
    bool muted = false;
};

struct TrackResized {
    std::string identity;
    VideoSource source = VideoSource::CAMERA;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

// `source` is the video track the error is about, if any; `screen_audio` when it is about that.
struct Error {
    std::uint64_t request = 0;
    std::string code;
    std::string message;
    std::optional<VideoSource> source;
    bool screen_audio = false;
};

struct ShareableApps {
    std::vector<ShareableApp> apps;
};

struct MicrophoneLevel {
    float level_db = -100;
    bool open = false;
};

} // namespace binguschat::core::detail::voice

namespace binguschat::core::detail {

using VoiceEngineEvent
    = std::variant<voice::Connected, voice::Reconnecting, voice::Reconnected, voice::Disconnected, voice::Speakers, voice::Level, voice::Devices, voice::Error,
    voice::TrackPublished, voice::TrackUnpublished, voice::TrackMuted, voice::TrackResized, voice::ShareableApps, voice::MicrophoneLevel>;

class VoiceEngine {
public:
    // Called on an engine thread for each event, in order. It must not block, and must not call
    // back into the engine.
    using Sink = std::function<void(VoiceEngineEvent&&)>;

    // Called on an engine thread for each frame of a watched track. The same rules as the sink.
    using VideoSink = std::function<void(std::string_view identity, VideoSource source, std::unique_ptr<VideoFrame> frame)>;

    // Whether this build has a voice engine. Without one create() always fails.
    [[nodiscard]] static bool supported() noexcept;

    // Null when voice is not built in, or the engine could not start.
    [[nodiscard]] static std::unique_ptr<VoiceEngine> create(Sink sink, VideoSink video);

    // Leaves the call and joins the engine's threads. Never from the sink.
    ~VoiceEngine();

    VoiceEngine(const VoiceEngine&) = delete;
    VoiceEngine& operator=(const VoiceEngine&) = delete;
    VoiceEngine(VoiceEngine&&) = delete;
    VoiceEngine& operator=(VoiceEngine&&) = delete;

    void connect(const std::string& url, const std::string& token);
    void disconnect();
    void set_muted(bool muted);
    void set_deafened(bool deafened);
    // Answered by a device list or an error carrying `request`, which must not be 0.
    void list_devices(AudioKind kind, std::uint64_t request);
    void select_device(AudioKind kind, const std::string& name, std::uint64_t request);
    void set_camera(bool enabled, std::uint32_t width, std::uint32_t height, std::uint32_t fps);
    void set_screen(bool enabled, std::uint32_t max_height, std::uint32_t fps, std::uint32_t kbps, bool motion);
    void set_screen_audio(bool enabled, bool all_apps, const std::vector<std::string>& apps, std::uint32_t kbps);
    void watch_shareable_apps(bool watching);
    void set_noise_suppression(NoiseSuppression suppression);
    void set_input_sensitivity(bool automatic, float threshold_db);
    void set_microphone_check(MicrophoneCheck mode, std::uint64_t request);
    void watch(const std::string& identity, VideoSource source, VideoQuality quality);
    void unwatch(const std::string& identity, VideoSource source);
    void set_screen_volume(const std::string& identity, float volume);

    // Thread-safe, never blocks. False when the frame was not taken.
    bool push_frame(VideoSource source, const VideoFrameView& frame);

private:
    struct Impl;

    explicit VoiceEngine(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

} // namespace binguschat::core::detail
