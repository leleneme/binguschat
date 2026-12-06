// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "api/audio/audio_processing.h"

struct DenoiseState;

namespace livekit_ffi {

// The microphone's last step, after echo cancellation and gain control: RNNoise, then a gate that
// lets through only what is loud enough, or only speech. The settings are process-wide, like the
// microphone.
class CaptureProcessor : public webrtc::CustomProcessing {
 public:
  CaptureProcessor();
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

  bool rnnoise_rate_ = false;
  std::vector<std::unique_ptr<DenoiseState, Destroy>> states_;
  std::vector<float> scratch_;
  int hold_ = 0;
  float gain_ = 0;
};

// The audio processing with the capture step and a 48 kHz internal rate, kept so echo cancellation
// can be turned off later.
std::unique_ptr<webrtc::AudioProcessingBuilderInterface> create_audio_processing_builder();

}  // namespace livekit_ffi

extern "C" {

// 0 off, 1 low (limited reduction), 2 high.
void binguschat_capture_set_suppression(int level);

// Automatic lets through speech only; otherwise frames at or above the threshold, in dBFS.
void binguschat_capture_set_gate(bool automatic, float threshold_db);

// Off while the microphone is played back locally, which echo cancellation would take for echo.
// A call that starts sending turns it on again.
void binguschat_capture_set_echo_cancellation(bool enabled);

// The loudest frame since the last call, in dBFS, and whether the gate let any through. Returns how
// many frames were processed meanwhile: 0 when the microphone is not running.
uint32_t binguschat_capture_take_level(float* peak_db, bool* open);
}
