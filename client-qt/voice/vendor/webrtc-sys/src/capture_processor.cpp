// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "livekit/capture_processor.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

#include "api/audio/builtin_audio_processing_builder.h"
#include "modules/audio_processing/audio_buffer.h"
#include "rnnoise.h"

namespace livekit_ffi {

namespace {

constexpr int RNNOISE_RATE = 48000;
constexpr size_t RNNOISE_FRAME = 480;

constexpr int SUPPRESSION_OFF = 0;
constexpr int SUPPRESSION_LOW = 1;

// Low keeps noise 15 dB down instead of removing it, which sounds more natural on hard noise.
constexpr float LOW_GAIN_FLOOR = 0.178F;

constexpr float SILENCE_DB = -100.0F;
constexpr float VOICE_PROBABILITY = 0.5F;

// The gate stays open this many 10 ms frames after the last loud or spoken one, so word endings
// and short pauses are kept.
constexpr int HOLD_FRAMES = 25;

struct Settings {
  std::atomic<int> suppression { 2 };
  std::atomic<bool> automatic { true };
  std::atomic<float> threshold_db { -50.0F };
};

struct Level {
  std::atomic<float> peak_db { SILENCE_DB };
  std::atomic<bool> open { false };
  std::atomic<uint32_t> frames { 0 };
};

Settings settings;
Level level;

std::mutex processing_lock;
webrtc::scoped_refptr<webrtc::AudioProcessing> processing;

class Builder : public webrtc::AudioProcessingBuilderInterface {
 public:
  webrtc::scoped_refptr<webrtc::AudioProcessing> Build(const webrtc::Environment& env) override {
    webrtc::AudioProcessing::Config config;
    config.pipeline.maximum_internal_processing_rate = RNNOISE_RATE;

    webrtc::BuiltinAudioProcessingBuilder builder { config };
    builder.SetCapturePostProcessing(std::make_unique<CaptureProcessor>());

    auto built = builder.Build(env);

    std::lock_guard lock { processing_lock };
    processing = built;
    return built;
  }
};

float level_of(webrtc::AudioBuffer* audio) {
  double sum = 0;
  float* const* channels = audio->channels();

  for (size_t channel = 0; channel < audio->num_channels(); ++channel) {
    for (size_t i = 0; i < audio->num_frames(); ++i) {
      double sample = channels[channel][i] / 32768.0;
      sum += sample * sample;
    }
  }

  size_t count = audio->num_channels() * audio->num_frames();

  if (count == 0 || sum <= 0) {
    return SILENCE_DB;
  }

  return std::max(SILENCE_DB, static_cast<float>(10.0 * std::log10(sum / static_cast<double>(count))));
}

void report(float level_db, bool open) {
  float peak = level.peak_db.load(std::memory_order_relaxed);

  while (level_db > peak && !level.peak_db.compare_exchange_weak(peak, level_db, std::memory_order_relaxed)) {
  }

  if (open) {
    level.open.store(true, std::memory_order_relaxed);
  }

  level.frames.fetch_add(1, std::memory_order_relaxed);
}

}  // namespace

CaptureProcessor::CaptureProcessor() = default;

CaptureProcessor::~CaptureProcessor() = default;

void CaptureProcessor::Destroy::operator()(DenoiseState* state) const {
  rnnoise_destroy(state);
}

// RNNoise runs only at 48 kHz; at other rates nothing is removed and the automatic gate stays open.
void CaptureProcessor::Initialize(int sample_rate_hz, int num_channels) {
  rnnoise_rate_ = sample_rate_hz == RNNOISE_RATE;
  states_.clear();
  hold_ = 0;
  gain_ = 0;

  for (int channel = 0; channel < num_channels; ++channel) {
    states_.emplace_back(rnnoise_create(nullptr));
  }
}

void CaptureProcessor::Process(webrtc::AudioBuffer* audio) {
  int suppression = settings.suppression.load(std::memory_order_relaxed);
  bool automatic = settings.automatic.load(std::memory_order_relaxed);
  bool rnnoise = rnnoise_rate_ && audio->num_frames() == RNNOISE_FRAME;

  float voice = 1.0F;

  if (rnnoise && (suppression != SUPPRESSION_OFF || automatic)) {
    voice = denoise(audio, suppression);
  }

  float level_db = level_of(audio);
  bool loud = automatic ? voice >= VOICE_PROBABILITY : level_db >= settings.threshold_db.load(std::memory_order_relaxed);

  if (loud) {
    hold_ = HOLD_FRAMES;
  } else if (hold_ > 0) {
    --hold_;
  }

  bool open = hold_ > 0;
  apply_gate(audio, open);
  report(level_db, open);
}

// The highest voice probability of the channels. With suppression off RNNoise only listens, on a
// copy.
float CaptureProcessor::denoise(webrtc::AudioBuffer* audio, int suppression) {
  while (states_.size() < audio->num_channels()) {
    states_.emplace_back(rnnoise_create(nullptr));
  }

  float floor = suppression == SUPPRESSION_LOW ? LOW_GAIN_FLOOR : 0.0F;
  float voice = 0.0F;
  float* const* channels = audio->channels();

  for (size_t channel = 0; channel < audio->num_channels(); ++channel) {
    DenoiseState* state = states_[channel].get();
    rnnoise_set_gain_floor(state, floor);

    float* out = channels[channel];

    if (suppression == SUPPRESSION_OFF) {
      scratch_.resize(audio->num_frames());
      out = scratch_.data();
    }

    voice = std::max(voice, rnnoise_process_frame(state, out, channels[channel]));
  }

  return voice;
}

// Opening and closing fade over one frame, so the gate does not click.
void CaptureProcessor::apply_gate(webrtc::AudioBuffer* audio, bool open) {
  float target = open ? 1.0F : 0.0F;

  if (gain_ == 1.0F && target == 1.0F) {
    return;
  }

  float* const* channels = audio->channels();
  size_t frames = audio->num_frames();

  for (size_t channel = 0; channel < audio->num_channels(); ++channel) {
    for (size_t i = 0; i < frames; ++i) {
      float gain = gain_ + (target - gain_) * static_cast<float>(i + 1) / static_cast<float>(frames);
      channels[channel][i] *= gain;
    }
  }

  gain_ = target;
}

std::string CaptureProcessor::ToString() const {
  return "Binguschat capture";
}

std::unique_ptr<webrtc::AudioProcessingBuilderInterface> create_audio_processing_builder() {
  return std::make_unique<Builder>();
}

}  // namespace livekit_ffi

void binguschat_capture_set_suppression(int level) {
  livekit_ffi::settings.suppression.store(level, std::memory_order_relaxed);
}

void binguschat_capture_set_gate(bool automatic, float threshold_db) {
  livekit_ffi::settings.automatic.store(automatic, std::memory_order_relaxed);
  livekit_ffi::settings.threshold_db.store(threshold_db, std::memory_order_relaxed);
}

void binguschat_capture_set_echo_cancellation(bool enabled) {
  std::lock_guard lock { livekit_ffi::processing_lock };

  if (livekit_ffi::processing) {
    webrtc::AudioProcessing::Config config = livekit_ffi::processing->GetConfig();
    config.echo_canceller.enabled = enabled;
    livekit_ffi::processing->ApplyConfig(config);
  }
}

uint32_t binguschat_capture_take_level(float* peak_db, bool* open) {
  *peak_db = livekit_ffi::level.peak_db.exchange(livekit_ffi::SILENCE_DB, std::memory_order_relaxed);
  *open = livekit_ffi::level.open.exchange(false, std::memory_order_relaxed);
  return livekit_ffi::level.frames.exchange(0, std::memory_order_relaxed);
}
