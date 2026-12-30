// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <cstddef>
#include <cstdint>

// Included on both sides of the engine's C++ library boundary: plain types only.
namespace binguschat::voice {

struct Nv12Planes {
    uint8_t* y = nullptr;
    uint8_t* uv = nullptr;
    int y_stride = 0;
    int uv_stride = 0;
};

struct EncodedPacket {
    const uint8_t* data = nullptr;
    size_t size = 0;
    bool key = false;
};

// H.264 constrained baseline on the GPU, one packet out for every frame in.
class HardwareEncoder {
public:
    virtual const char* name() const noexcept = 0;

    // Each change costs a key frame, so a small one may never be applied.
    virtual void set_bitrate(uint32_t bps) noexcept = 0;

    // The picture to fill before encode(). False, as from encode(), when the encoder is of no more use.
    virtual bool map(Nv12Planes& planes) noexcept = 0;

    // The packet is valid until the next call.
    virtual bool encode(bool key, EncodedPacket& packet) noexcept = 0;

    virtual void destroy() noexcept = 0;

protected:
    ~HardwareEncoder() = default;
};

// Null when the machine has no hardware encoder that takes this.
HardwareEncoder* open_hardware_encoder(
    int width, int height, int fps, uint32_t bps, uint32_t max_bps) noexcept;

} // namespace binguschat::voice
