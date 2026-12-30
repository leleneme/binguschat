// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "screen_audio.hpp"

#include "binguschat_voice.h"

namespace binguschat::voice {

// options() is left empty: libwebrtc applies those of any sent track to the microphone's processing.
void ScreenAudioSource::push(const int16_t* samples)
{
    std::lock_guard lock(mutex_);

    for (webrtc::AudioTrackSinkInterface* sink : sinks_) {
        sink->OnData(samples, 16, BV_SCREEN_AUDIO_RATE, 2, BV_SCREEN_AUDIO_FRAME);
    }
}

void ScreenAudioSource::AddSink(webrtc::AudioTrackSinkInterface* sink)
{
    std::lock_guard lock(mutex_);
    sinks_.push_back(sink);
}

void ScreenAudioSource::RemoveSink(webrtc::AudioTrackSinkInterface* sink)
{
    std::lock_guard lock(mutex_);
    std::erase(sinks_, sink);
}

} // namespace binguschat::voice
