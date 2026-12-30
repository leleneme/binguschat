// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "voice/app_audio.hpp"

#include "binguschat/core/time.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <unordered_map>
#include <vector>

namespace binguschat::core::detail::media {

// Mixes streams of interleaved stereo floats. They come from the same audio graph, so they deliver
// at the same pace: a frame goes out once each stream still playing has one. Single-threaded.
class AppAudioMixer {
public:
    using Output = std::function<void(std::span<const std::int16_t, APP_AUDIO_SAMPLES>)>;

    explicit AppAudioMixer(Output output);

    void push(std::uint32_t stream, std::span<const float> samples);
    void remove(std::uint32_t stream);

private:
    struct Queue {
        // Never beyond the capacity reserved at first, so pushing does not allocate.
        std::vector<float> samples;
        std::size_t mixed = 0;
        Deadline last;
    };

    void drain();

    Output output_;
    std::unordered_map<std::uint32_t, Queue> queues_;
    std::array<float, APP_AUDIO_SAMPLES> mixed_ { };
    std::array<std::int16_t, APP_AUDIO_SAMPLES> frame_ { };
};

} // namespace binguschat::core::detail::media
