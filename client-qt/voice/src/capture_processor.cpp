// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "capture_processor.hpp"

#include "binguschat_voice.h"
#include "modules/audio_processing/audio_buffer.h"
#include "rnnoise.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace binguschat::voice {

namespace {

    constexpr int RNNOISE_RATE = 48000;
    constexpr size_t RNNOISE_FRAME = 480;

    // Low keeps noise 15 dB down instead of removing it, which sounds more natural on hard noise.
    constexpr float LOW_GAIN_FLOOR = 0.178F;

    constexpr float SILENCE_DB = -100.0F;
    constexpr float VOICE_PROBABILITY = 0.5F;

    // The gate stays open this many 10 ms frames after the last loud or spoken one, so word endings
    // and short pauses are kept.
    constexpr int HOLD_FRAMES = 25;

    float level_of(webrtc::AudioBuffer* audio)
    {
        double sum = 0;
        float* const* channels = audio->channels();

        for (size_t channel = 0; channel < audio->num_channels(); ++channel) {
            for (size_t i = 0; i < audio->num_frames(); ++i) {
                const double sample = static_cast<double>(channels[channel][i]) / 32768.0;
                sum += sample * sample;
            }
        }

        const size_t count = audio->num_channels() * audio->num_frames();

        if (count == 0 || sum <= 0) {
            return SILENCE_DB;
        }

        return std::max(SILENCE_DB, static_cast<float>(10.0 * std::log10(sum / static_cast<double>(count))));
    }

} // namespace

void CaptureLevel::report(float level_db, bool open)
{
    float peak = peak_db_.load(std::memory_order_relaxed);

    while (level_db > peak && !peak_db_.compare_exchange_weak(peak, level_db, std::memory_order_relaxed)) { }

    if (open) {
        open_.store(true, std::memory_order_relaxed);
    }
}

CaptureLevel::Reading CaptureLevel::take()
{
    return { peak_db_.exchange(SILENCE_DB, std::memory_order_relaxed),
        open_.exchange(false, std::memory_order_relaxed) };
}

CaptureProcessor::CaptureProcessor(
    std::shared_ptr<const CaptureSettings> settings, std::shared_ptr<CaptureLevel> level)
    : settings_(std::move(settings))
    , level_(std::move(level))
{
}

CaptureProcessor::~CaptureProcessor() = default;

void CaptureProcessor::Destroy::operator()(DenoiseState* state) const
{
    rnnoise_destroy(state);
}

// RNNoise runs only at 48 kHz; at other rates nothing is removed and the automatic gate stays open.
void CaptureProcessor::Initialize(int sample_rate_hz, int num_channels)
{
    rnnoise_rate_ = sample_rate_hz == RNNOISE_RATE;
    states_.clear();
    hold_ = 0;
    gain_ = 0;
    add_states(static_cast<size_t>(num_channels));
}

void CaptureProcessor::add_states(size_t count)
{
    while (states_.size() < count) {
        states_.emplace_back(rnnoise_create(nullptr));
    }
}

void CaptureProcessor::Process(webrtc::AudioBuffer* audio)
{
    const int suppression = settings_->suppression.load(std::memory_order_relaxed);
    const bool automatic = settings_->automatic.load(std::memory_order_relaxed);
    const bool rnnoise = rnnoise_rate_ && audio->num_frames() == RNNOISE_FRAME;

    float voice = 1.0F;

    if (rnnoise && (suppression != BV_NOISE_SUPPRESSION_OFF || automatic)) {
        voice = denoise(audio, suppression);
    }

    const float level_db = level_of(audio);
    const bool loud = automatic ? voice >= VOICE_PROBABILITY
                                : level_db >= settings_->threshold_db.load(std::memory_order_relaxed);

    if (loud) {
        hold_ = HOLD_FRAMES;
    } else if (hold_ > 0) {
        --hold_;
    }

    apply_gate(audio, hold_ > 0);
    level_->report(level_db, hold_ > 0);
}

// The highest voice probability of the channels. With suppression off RNNoise only listens, on a
// copy.
float CaptureProcessor::denoise(webrtc::AudioBuffer* audio, int suppression)
{
    add_states(audio->num_channels());

    const float floor = suppression == BV_NOISE_SUPPRESSION_LOW ? LOW_GAIN_FLOOR : 0.0F;
    float voice = 0.0F;
    float* const* channels = audio->channels();

    for (size_t channel = 0; channel < audio->num_channels(); ++channel) {
        DenoiseState* state = states_[channel].get();
        rnnoise_set_gain_floor(state, floor);

        float* out = suppression == BV_NOISE_SUPPRESSION_OFF ? scratch_.data() : channels[channel];
        voice = std::max(voice, rnnoise_process_frame(state, out, channels[channel]));
    }

    return voice;
}

// Opening and closing fade over one frame, so the gate does not click.
void CaptureProcessor::apply_gate(webrtc::AudioBuffer* audio, bool open)
{
    const float target = open ? 1.0F : 0.0F;

    if (gain_ >= 1.0F && open) {
        return;
    }

    float* const* channels = audio->channels();
    const size_t frames = audio->num_frames();

    for (size_t channel = 0; channel < audio->num_channels(); ++channel) {
        for (size_t i = 0; i < frames; ++i) {
            const float step = static_cast<float>(i + 1) / static_cast<float>(frames);
            channels[channel][i] *= gain_ + (target - gain_) * step;
        }
    }

    gain_ = target;
}

std::string CaptureProcessor::ToString() const
{
    return "Binguschat capture";
}

} // namespace binguschat::voice
