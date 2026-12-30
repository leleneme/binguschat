// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat_voice.h"

#include "api/audio/audio_device.h"
#include "api/environment/environment.h"
#include "api/scoped_refptr.h"
#include "rtc_base/thread.h"

#include <string>
#include <vector>

namespace binguschat::voice {

struct DeviceList {
    std::vector<std::string> names;
    int current = -1;
};

enum class Selection {
    done,
    not_found,
    failed,
};

// The one audio device module libwebrtc sees, over the platform's. It outlives the peer
// connections, keeps the chosen devices and can create the platform module late.
class AudioDevice : public webrtc::AudioDeviceModule {
public:
    // The four below run on the worker thread.

    // False while there is no audio system; each call tries again.
    virtual bool ensure() = 0;
    virtual DeviceList list(BvAudioKind kind) = 0;
    virtual Selection select(BvAudioKind kind, const std::string& name) = 0;
    // Over what libwebrtc asks: recording starts only if `allowed`, and does not stop while `held`.
    virtual void limit_recording(bool allowed, bool held) = 0;
};

webrtc::scoped_refptr<AudioDevice> create_audio_device(const webrtc::Environment& env, webrtc::Thread* worker);

} // namespace binguschat::voice
