// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "api/audio/audio_processing.h"

struct DenoiseState;

namespace livekit_ffi {

// RNNoise on the microphone, after echo cancellation and gain control.
class NoiseSuppressor : public webrtc::CustomProcessing {
 public:
  NoiseSuppressor();
  ~NoiseSuppressor() override;

  void Initialize(int sample_rate_hz, int num_channels) override;
  void Process(webrtc::AudioBuffer* audio) override;
  std::string ToString() const override;

 private:
  struct Destroy {
    void operator()(DenoiseState* state) const;
  };

  bool active_ = false;
  std::vector<std::unique_ptr<DenoiseState, Destroy>> states_;
};

}  // namespace livekit_ffi
