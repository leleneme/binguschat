// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "api/audio/audio_processing.h"

#include <atomic>
#include <memory>
#include <string>
#include <vector>

struct DenoiseState;

namespace binguschat::voice {

struct CaptureSettings {
    // A BvNoiseSuppression.
    std::atomic<int> suppression { 2 };
    std::atomic<bool> automatic { true };
    std::atomic<float> threshold_db { -50.0F };
};

// The microphone's last step, after echo cancellation and gain control: RNNoise, then a gate that
// lets through only what is loud enough, or only speech.
class CaptureProcessor final : public webrtc::CustomProcessing {
public:
    explicit CaptureProcessor(std::shared_ptr<const CaptureSettings> settings);
    ~CaptureProcessor() override;

    void Initialize(int sample_rate_hz, int num_channels) override;
    void Process(webrtc::AudioBuffer* audio) override;
    std::string ToString() const override;

private:
    struct Destroy {
        void operator()(DenoiseState* state) const;
    };

    float denoise(webrtc::AudioBuffer* audio, int suppression);
    void apply_gate(webrtc::AudioBuffer* audio, bool open);

    std::shared_ptr<const CaptureSettings> settings_;
    bool rnnoise_rate_ = false;
    std::vector<std::unique_ptr<DenoiseState, Destroy>> states_;
    std::vector<float> scratch_;
    int hold_ = 0;
    float gain_ = 0;
};

} // namespace binguschat::voice
