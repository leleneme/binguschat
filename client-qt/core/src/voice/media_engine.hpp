// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "voice/livekit.hpp"

#include "binguschat/core/core.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

// The C++ side of the binguschat_voice C API; see binguschat_voice.h for what each command does.
namespace binguschat::core::detail::media {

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

// `request` is the device command answered, 0 for none.
struct Devices {
    std::uint64_t request = 0;
    AudioKind kind = AudioKind::INPUT;
    std::vector<std::string> names;
    std::optional<std::string> current;
};

struct Error {
    std::uint64_t request = 0;
    std::string code;
    std::string message;
};

struct Event {
    // As given to open(); 0 for devices.
    std::uint64_t connection = 0;
    std::variant<Offer, Candidate, ConnectionState, TrackAdded, TrackRemoved, Devices, Error> data;
};

class MediaEngine {
public:
    // Called on an engine thread for each event, in order. It must not block, and must not call
    // back into the engine.
    using Sink = std::function<void(Event&&)>;

    // Without it create() always fails.
    [[nodiscard]] static bool supported() noexcept;

    // Null when voice is not built in, or the engine could not start.
    [[nodiscard]] static std::unique_ptr<MediaEngine> create(Sink sink);

    // Never from the sink.
    ~MediaEngine();

    MediaEngine(const MediaEngine&) = delete;
    MediaEngine& operator=(const MediaEngine&) = delete;
    MediaEngine(MediaEngine&&) = delete;
    MediaEngine& operator=(MediaEngine&&) = delete;

    void open(std::uint64_t connection, const std::vector<livekit::IceServer>& servers, bool relay_only);
    void close();
    void add_microphone(const std::string& track);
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
    void list_audio_devices(AudioKind kind, std::uint64_t request);
    void select_audio_device(AudioKind kind, const std::string& name, std::uint64_t request);

private:
    struct Impl;

    explicit MediaEngine(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

} // namespace binguschat::core::detail::media
