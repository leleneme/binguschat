// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "binguschat/core/core.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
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

struct Error {
    std::uint64_t request = 0;
    std::string code;
    std::string message;
};

} // namespace binguschat::core::detail::voice

namespace binguschat::core::detail {

using VoiceEngineEvent
    = std::variant<voice::Connected, voice::Reconnecting, voice::Reconnected, voice::Disconnected, voice::Speakers, voice::Level, voice::Devices, voice::Error>;

class VoiceEngine {
public:
    // Called on an engine thread for each event, in order. It must not block, and must not call
    // back into the engine.
    using Sink = std::function<void(VoiceEngineEvent&&)>;

    // Whether this build has a voice engine. Without one create() always fails.
    [[nodiscard]] static bool supported() noexcept;

    // Null when voice is not built in, or the engine could not start.
    [[nodiscard]] static std::unique_ptr<VoiceEngine> create(Sink sink);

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
    void set_echo_cancellation(bool enabled);
    void set_noise_suppression(bool enabled);
    void set_auto_gain(bool enabled);

private:
    struct Impl;

    explicit VoiceEngine(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

} // namespace binguschat::core::detail
