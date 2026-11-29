// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

#include "binguschat_voice.h"

namespace {

struct Recorder {
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<BvEventKind> kinds;
    std::vector<BvErrorCode> errors;
    std::vector<BvAudioKind> device_lists;
    bool closed = false;
    int late_events = 0;
};

void on_event(void* user, const BvEvent* event)
{
    auto& recorder = *static_cast<Recorder*>(user);
    const std::lock_guard lock{recorder.mutex};

    if (recorder.closed) {
        ++recorder.late_events;
        return;
    }

    recorder.kinds.push_back(event->kind);

    if (event->kind == BV_EVENT_ERROR) {
        recorder.errors.push_back(event->data.error.code);
    } else if (event->kind == BV_EVENT_AUDIO_DEVICES) {
        recorder.device_lists.push_back(event->data.audio_devices.kind);
    }

    recorder.changed.notify_all();
}

bool check(bool condition, const char* what)
{
    if (!condition) {
        std::fprintf(stderr, "FAILED: %s\n", what);
    }

    return condition;
}

template <typename Predicate>
bool wait_for(Recorder& recorder, Predicate predicate)
{
    std::unique_lock lock{recorder.mutex};
    return recorder.changed.wait_for(lock, std::chrono::seconds(20), predicate);
}

}  // namespace

int main()
{
    Recorder recorder;

    BvEngine* engine = bv_engine_new(&on_event, &recorder);

    if (!check(engine != nullptr, "engine created")) {
        return EXIT_FAILURE;
    }

    bv_set_echo_cancellation(engine, true);
    bv_set_noise_suppression(engine, true);
    bv_set_auto_gain_control(engine, true);
    bv_set_microphone_muted(engine, true);
    bv_set_deafened(engine, true);
    bv_set_deafened(engine, false);

    bv_audio_devices(engine, BV_AUDIO_INPUT, 1);
    bv_audio_devices(engine, BV_AUDIO_OUTPUT, 2);

    // A machine without audio answers each request with an error instead of a list.
    const bool answered = wait_for(recorder, [&recorder] {
        return recorder.kinds.size() >= 2;
    });

    bool ok = check(answered, "both device requests were answered");

    bv_connect(engine, nullptr, nullptr);

    ok = check(wait_for(recorder, [&recorder] {
        for (const auto code : recorder.errors) {
            if (code == BV_ERROR_INVALID_ARGUMENT) {
                return true;
            }
        }

        return false;
    }), "a connect without a url is rejected") && ok;

    bv_disconnect(engine);
    bv_engine_free(engine);

    {
        const std::lock_guard lock{recorder.mutex};
        recorder.closed = true;
    }

    // Anything arriving after the free would have been counted; give it a moment to show up.
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    {
        const std::lock_guard lock{recorder.mutex};
        ok = check(recorder.late_events == 0, "no events after bv_engine_free") && ok;
    }

    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
