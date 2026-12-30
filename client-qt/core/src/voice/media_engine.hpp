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

// The C++ side of the binguschat_voice C API; see binguschat_voice.h for what each command does.
namespace binguschat::core::detail::media {

struct IceServer {
    std::vector<std::string> urls;
    std::string username;
    std::string credential;
};

struct Offer {
    std::string sdp;
};

struct Candidate {
    std::string mid;
    std::int32_t line = 0;
    std::string candidate;
};

enum class ConnectionState {
    CONNECTED,
    INTERRUPTED,
    FAILED,
};

struct TrackAdded {
    std::string track;
    std::string stream;
    bool audio = false;
};

struct TrackRemoved {
    std::string track;
};

struct MicrophoneLevel {
    float level_db = -100;
    bool open = false;
};

// `request` is the device command answered, 0 for none.
struct Devices {
    std::uint64_t request = 0;
    AudioKind kind = AudioKind::INPUT;
    std::vector<std::string> names;
    std::optional<std::string> current;
};

// The size a remote video track arrives at, upright.
struct VideoSize {
    std::string track;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

struct Error {
    std::uint64_t request = 0;
    std::string code;
    std::string message;
};

struct Event {
    // As given to open(); 0 for devices and the microphone check.
    std::uint64_t connection = 0;
    std::variant<Offer, Candidate, ConnectionState, TrackAdded, TrackRemoved, VideoSize, Devices, MicrophoneLevel, Error> data;
};

struct VideoLayer {
    // How many times smaller than the largest one.
    std::uint32_t divisor = 1;
    std::uint32_t kbps = 0;
};

struct VideoSettings {
    // 0 is no limit.
    std::uint32_t max_width = 0;
    std::uint32_t max_height = 0;
    std::uint32_t fps = 0;
    bool motion = false;

    // From the smallest.
    std::vector<VideoLayer> layers;
};

class MediaEngine {
public:
    // Called on an engine thread for each event, in order. It must not block, and must not call
    // back into the engine.
    using Sink = std::function<void(Event&&)>;

    // Called on engine threads with every frame of a remote video track. The same rules as Sink.
    using FrameSink = std::function<void(std::string_view track, std::unique_ptr<VideoFrame>)>;

    // Without it create() always fails.
    [[nodiscard]] static bool supported() noexcept;
    [[nodiscard]] static bool hardware_encoding_supported() noexcept;

    // Null when voice is not built in, or the engine could not start.
    [[nodiscard]] static std::unique_ptr<MediaEngine> create(Sink sink, FrameSink frames);

    // Never from the sink.
    ~MediaEngine();

    MediaEngine(const MediaEngine&) = delete;
    MediaEngine& operator=(const MediaEngine&) = delete;
    MediaEngine(MediaEngine&&) = delete;
    MediaEngine& operator=(MediaEngine&&) = delete;

    void open(std::uint64_t connection, const std::vector<IceServer>& servers, bool relay_only);
    void close();
    void add_microphone(const std::string& track);
    void add_screen_audio(const std::string& track, std::uint32_t kbps);
    void set_screen_audio_bitrate(const std::string& track, std::uint32_t kbps);

    // On the calling thread: APP_AUDIO_SAMPLES samples. False when there is no track for them.
    bool push_screen_audio(const std::int16_t* samples);
    void add_video(VideoSource source, const std::string& track, const VideoSettings& settings);
    void update_video(const std::string& track, const VideoSettings& settings);
    void set_video_layers(const std::string& track, std::uint32_t active);

    // On the calling thread, from any thread. False when the frame was not taken.
    bool push_frame(VideoSource source, const VideoFrameView& frame);
    void remove_track(const std::string& track);
    void add_receivers(std::uint32_t audio, std::uint32_t video);
    void create_offer();
    void set_answer(const std::string& sdp);
    void add_candidate(const std::string& mid, std::int32_t line, const std::string& candidate);
    void set_track_volume(const std::string& track, float volume);
    void set_muted(bool muted);
    void set_deafened(bool deafened);
    void set_noise_suppression(NoiseSuppression suppression);
    void set_input_sensitivity(bool automatic, float threshold_db);
    void set_hardware_encoding(bool enabled);
    void set_microphone_check(MicrophoneCheck mode, std::uint64_t request);
    void list_audio_devices(AudioKind kind, std::uint64_t request);
    void select_audio_device(AudioKind kind, const std::string& name, std::uint64_t request);

private:
    struct Impl;

    explicit MediaEngine(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

} // namespace binguschat::core::detail::media
