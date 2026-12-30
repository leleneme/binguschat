// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "api/media_stream_interface.h"
#include "api/notifier.h"

#include <cstdint>
#include <mutex>
#include <vector>

namespace binguschat::voice {

// The sound of one screen audio track, kept apart from the microphone and its processing. push() may
// be called from any thread, one at a time.
class ScreenAudioSource : public webrtc::Notifier<webrtc::AudioSourceInterface> {
public:
    void push(const int16_t* samples);

    SourceState state() const override { return kLive; }
    bool remote() const override { return false; }
    bool is_external_source() const override { return true; }

    void AddSink(webrtc::AudioTrackSinkInterface* sink) override;
    void RemoveSink(webrtc::AudioTrackSinkInterface* sink) override;

private:
    std::mutex mutex_;
    std::vector<webrtc::AudioTrackSinkInterface*> sinks_;
};

} // namespace binguschat::voice
