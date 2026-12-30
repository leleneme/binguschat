// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "api/audio/audio_processing.h"
#include "api/audio_options.h"

#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

struct DenoiseState;

namespace binguschat::voice {

inline constexpr int MICROPHONE_BPS = 48000;

// libwebrtc's noise suppression stays off, as CaptureProcessor does it.
inline webrtc::AudioOptions microphone_options(bool echo_cancellation)
{
    webrtc::AudioOptions options;
    options.echo_cancellation = echo_cancellation;
    options.auto_gain_control = true;
    options.noise_suppression = false;

    return options;
}

struct CaptureSettings {
    // A BvNoiseSuppression.
    std::atomic<int> suppression { 2 };
    std::atomic<bool> automatic { true };
    std::atomic<float> threshold_db { -50.0F };
};

// The microphone as processed, after noise suppression and before the gate.
class CaptureLevel {
public:
    struct Reading {
        float peak_db = -100.0F;
        bool open = false;
    };

    void report(float level_db, bool open);
    // The loudest since the last one, and whether the gate let anything through.
    Reading take();

private:
    std::atomic<float> peak_db_ { -100.0F };
    std::atomic<bool> open_ { false };
};

// The microphone's last step, after echo cancellation and gain control: RNNoise, then a gate that
// lets through only what is loud enough, or only speech.
class CaptureProcessor final : public webrtc::CustomProcessing {
public:
    CaptureProcessor(std::shared_ptr<const CaptureSettings> settings, std::shared_ptr<CaptureLevel> level);
    ~CaptureProcessor() override;

    void Initialize(int sample_rate_hz, int num_channels) override;
    void Process(webrtc::AudioBuffer* audio) override;
    std::string ToString() const override;

private:
    struct Destroy {
        void operator()(DenoiseState* state) const;
    };

    void add_states(size_t count);
    float denoise(webrtc::AudioBuffer* audio, int suppression);
    void apply_gate(webrtc::AudioBuffer* audio, bool open);

    std::shared_ptr<const CaptureSettings> settings_;
    std::shared_ptr<CaptureLevel> level_;
    bool rnnoise_rate_ = false;
    std::vector<std::unique_ptr<DenoiseState, Destroy>> states_;

    // Takes RNNoise's output when it only listens.
    std::array<float, 480> scratch_ { };
    int hold_ = 0;
    float gain_ = 0;
};

} // namespace binguschat::voice
