// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat_voice.h"

#include <cstddef>
#include <cstdint>

// Included on both sides of the engine's C++ library boundary: plain types only.
namespace binguschat::voice {

struct PicturePlanes {
    uint8_t* y = nullptr;
    uint8_t* u = nullptr; // U and V interleaved, when there is no V plane
    uint8_t* v = nullptr;
    int y_stride = 0;
    int uv_stride = 0;
};

struct EncodedPacket {
    const uint8_t* data = nullptr;
    size_t size = 0; // 0 when the frame was skipped to keep to the bitrate
    bool key = false;
};

// H.264 constrained baseline, at most one packet out for every frame in and none later.
class ScreenEncoder {
public:
    virtual const char* name() const noexcept = 0;
    virtual bool hardware() const noexcept = 0;

    virtual void set_rates(uint32_t bps, double fps) noexcept = 0;

    // The picture to fill before encode(). False, as from encode(), when the encoder is of no more use.
    virtual bool map(PicturePlanes& planes) noexcept = 0;

    // The packet is valid until the next call.
    virtual bool encode(bool key, EncodedPacket& packet) noexcept = 0;

    virtual void destroy() noexcept = 0;

protected:
    ~ScreenEncoder() = default;
};

struct ScreenEncoderOptions {
    int width = 0;
    int height = 0;
    int fps = 0;
    uint32_t bps = 0;
    uint32_t max_bps = 0; // 0 for no limit
    BvLogCallback log = nullptr; // required
};

// Null when the machine cannot encode this.
ScreenEncoder* open_hardware_encoder(const ScreenEncoderOptions& options) noexcept;
ScreenEncoder* open_software_encoder(const ScreenEncoderOptions& options) noexcept;

} // namespace binguschat::voice
