// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "voice/app_audio_mixer.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <limits>
#include <utility>

namespace binguschat::core::detail::media {

namespace {

    // A stream that sent nothing for this long has paused, and is no longer waited for.
    constexpr std::chrono::milliseconds IDLE { 200 };

    // The most one stream may get ahead while another lags: past it the lagging one is filled with
    // silence.
    constexpr std::size_t MAX_LAG_SAMPLES = APP_AUDIO_SAMPLES * 10;

    constexpr std::size_t MAX_QUEUED_SAMPLES = APP_AUDIO_SAMPLES * 50;

    void discard(std::vector<float>& samples, std::size_t count)
    {
        samples.erase(samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(count));
    }

} // namespace

AppAudioMixer::AppAudioMixer(Output output)
    : output_ { std::move(output) }
{
}

void AppAudioMixer::push(std::uint32_t stream, std::span<const float> samples)
{
    Queue& queue = queues_[stream];

    queue.samples.insert(queue.samples.end(), samples.begin(), samples.end());
    queue.last = Clock::now();

    if (queue.samples.size() > MAX_QUEUED_SAMPLES) {
        discard(queue.samples, queue.samples.size() - MAX_QUEUED_SAMPLES);
    }

    drain();
}

void AppAudioMixer::remove(std::uint32_t stream)
{
    queues_.erase(stream);
    drain();
}

void AppAudioMixer::drain()
{
    Deadline now = Clock::now();
    auto playing = [now](const Queue& queue) { return now - queue.last <= IDLE; };

    for (auto& [stream, queue] : queues_) {
        if (!playing(queue)) {
            queue.samples.clear();
        }
    }

    while (true) {
        std::size_t fewest = std::numeric_limits<std::size_t>::max();
        std::size_t most = 0;

        for (const auto& [stream, queue] : queues_) {
            if (playing(queue)) {
                fewest = std::min(fewest, queue.samples.size());
                most = std::max(most, queue.samples.size());
            }
        }

        if (most == 0 || (fewest < APP_AUDIO_SAMPLES && most < MAX_LAG_SAMPLES)) {
            return;
        }

        mixed_.fill(0);

        for (auto& [stream, queue] : queues_) {
            if (!playing(queue)) {
                continue;
            }

            std::size_t count = std::min(queue.samples.size(), APP_AUDIO_SAMPLES);

            for (std::size_t i = 0; i < count; ++i) {
                mixed_[i] += queue.samples[i];
            }

            discard(queue.samples, count);
        }

        std::ranges::transform(mixed_, frame_.begin(), [](float sample) {
            return static_cast<std::int16_t>(std::clamp(sample, -1.0F, 1.0F) * std::numeric_limits<std::int16_t>::max());
        });

        output_(frame_);
    }
}

} // namespace binguschat::core::detail::media
