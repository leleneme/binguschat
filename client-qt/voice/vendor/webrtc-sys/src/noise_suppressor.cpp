// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "livekit/noise_suppressor.h"

#include "modules/audio_processing/audio_buffer.h"
#include "rnnoise.h"

namespace livekit_ffi {

namespace {

constexpr int RNNOISE_RATE = 48000;
constexpr size_t RNNOISE_FRAME = 480;

}  // namespace

NoiseSuppressor::NoiseSuppressor() = default;

NoiseSuppressor::~NoiseSuppressor() = default;

void NoiseSuppressor::Destroy::operator()(DenoiseState* state) const {
  rnnoise_destroy(state);
}

// RNNoise runs only at 48 kHz; other rates pass through untouched.
void NoiseSuppressor::Initialize(int sample_rate_hz, int num_channels) {
  active_ = sample_rate_hz == RNNOISE_RATE;
  states_.clear();

  for (int channel = 0; channel < num_channels; ++channel) {
    states_.emplace_back(rnnoise_create(nullptr));
  }
}

void NoiseSuppressor::Process(webrtc::AudioBuffer* audio) {
  if (!active_ || audio->num_frames() != RNNOISE_FRAME) {
    return;
  }

  while (states_.size() < audio->num_channels()) {
    states_.emplace_back(rnnoise_create(nullptr));
  }

  float* const* channels = audio->channels();

  for (size_t channel = 0; channel < audio->num_channels(); ++channel) {
    rnnoise_process_frame(states_[channel].get(), channels[channel], channels[channel]);
  }
}

std::string NoiseSuppressor::ToString() const {
  return "RNNoise";
}

}  // namespace livekit_ffi
