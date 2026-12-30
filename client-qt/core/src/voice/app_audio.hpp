// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat/core/core.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

// What other applications play: the list of those playing, and the sound of the chosen ones.
namespace binguschat::core::detail::media {

// 10 ms of interleaved stereo at 48 kHz.
inline constexpr std::size_t APP_AUDIO_SAMPLES = 960;

class AppAudio {
public:
    // Called one at a time, on the audio thread or inside a call to this class. They must not block
    // or call back into it.
    struct Sinks {
        // While watching: at once and on every change, sorted by name.
        std::function<void(std::vector<ShareableApp>&&)> apps;

        // The captured applications mixed.
        std::function<void(std::span<const std::int16_t, APP_AUDIO_SAMPLES>)> frames;

        // The audio server went away; nothing more is reported.
        std::function<void()> lost;
    };

    // Null when the audio server cannot be reached, or on platforms without support.
    [[nodiscard]] static std::unique_ptr<AppAudio> create(Sinks sinks);

    // No sink is called once this returns.
    ~AppAudio();

    AppAudio(const AppAudio&) = delete;
    AppAudio& operator=(const AppAudio&) = delete;
    AppAudio(AppAudio&&) = delete;
    AppAudio& operator=(AppAudio&&) = delete;

    void watch(bool watching);

    // The applications to capture, also those that start playing later; nothing captures none.
    void capture(std::optional<ScreenAudio> selection);

private:
    struct Impl;

    explicit AppAudio(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

} // namespace binguschat::core::detail::media
