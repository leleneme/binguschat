/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 leleneme */

#ifndef BINGUSCHAT_VOICE_H
#define BINGUSCHAT_VOICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The media engine: one WebRTC connection at a time, the microphone and the speakers.
//
// Commands are thread-safe, return at once and take effect in order. Strings are UTF-8 and copied.
// Failures arrive as events. Only plain C types cross this API.

typedef struct BvEngine BvEngine;

typedef enum BvAudioKind {
    BV_AUDIO_INPUT = 0,
    BV_AUDIO_OUTPUT = 1,
} BvAudioKind;

typedef enum BvNoiseSuppression {
    BV_NOISE_SUPPRESSION_OFF = 0,
    BV_NOISE_SUPPRESSION_LOW = 1,
    BV_NOISE_SUPPRESSION_HIGH = 2,
} BvNoiseSuppression;

typedef enum BvConnectionState {
    BV_CONNECTION_CONNECTED = 1,
    // Packets stopped arriving; it may still recover by itself.
    BV_CONNECTION_INTERRUPTED = 2,
    BV_CONNECTION_FAILED = 3,
} BvConnectionState;

typedef enum BvErrorCode {
    // The connection could not be created or negotiated. It is unusable and should be closed.
    BV_ERROR_NEGOTIATION_FAILED = 1,
    BV_ERROR_AUDIO_UNAVAILABLE = 2,
    BV_ERROR_DEVICE_NOT_FOUND = 3,
    BV_ERROR_DEVICE_FAILED = 4,
    BV_ERROR_INVALID_ARGUMENT = 5,
} BvErrorCode;

typedef enum BvEventKind {
    BV_EVENT_OFFER = 1,
    BV_EVENT_CANDIDATE = 2,
    BV_EVENT_CONNECTION_STATE = 3,
    BV_EVENT_REMOTE_TRACK_ADDED = 4,
    BV_EVENT_REMOTE_TRACK_REMOVED = 5,
    BV_EVENT_AUDIO_DEVICES = 6,
    BV_EVENT_ERROR = 7,
} BvEventKind;

// The media section a local track is sent in.
typedef struct BvTrackSection {
    const char* track;
    const char* mid;
} BvTrackSection;

typedef struct BvEvent {
    BvEventKind kind;

    // The connection the event is about, as given to bv_open; 0 for devices.
    uint64_t connection;

    union {
        struct {
            const char* sdp;
            const BvTrackSection* tracks;
            size_t count;
        } offer;

        struct {
            const char* mid;
            int32_t line;
            const char* candidate;
        } candidate;

        BvConnectionState connection_state;

        struct {
            // The track's and its stream's IDs in the remote description.
            const char* track;
            const char* stream;
            bool audio;
        } remote_track;

        struct {
            uint64_t request;
            BvAudioKind kind;
            const char* const* names;
            size_t count;
            // Index in `names`, or -1.
            int32_t current;
        } audio_devices;

        struct {
            // The device command that failed, or 0.
            uint64_t request;
            BvErrorCode code;
            const char* message;
        } error;
    } data;
} BvEvent;

// Called on one engine thread, in order. Everything in the event is valid only during the call. It
// must not block or call back into the engine.
typedef void (*BvEventCallback)(void* user, const BvEvent* event);

// NULL when libwebrtc could not start.
BvEngine* bv_engine_new(BvEventCallback callback, void* user);

// Closes the connection and joins the engine's threads; no callback runs after it returns.
void bv_engine_free(BvEngine* engine);

typedef struct BvIceServer {
    const char* const* urls;
    size_t url_count;
    const char* username;
    const char* credential;
} BvIceServer;

typedef struct BvConnectionOptions {
    const BvIceServer* ice_servers;
    size_t ice_server_count;
    bool relay_only;
} BvConnectionOptions;

// Opens a connection, closing the previous one. `connection` is the caller's, not 0, and repeated in
// its events. Commands below act on the open connection, and do nothing without one.
void bv_open(BvEngine* engine, uint64_t connection, const BvConnectionOptions* options);

void bv_close(BvEngine* engine);

// Adds the microphone, sent once negotiated. `track` is the caller's ID for it.
void bv_add_microphone(BvEngine* engine, const char* track);

// Stops sending a local track, for good once negotiated.
void bv_remove_track(BvEngine* engine, const char* track);

// Adds sections for this many more tracks to receive.
void bv_add_receivers(BvEngine* engine, uint32_t audio, uint32_t video);

// Answered by BV_EVENT_OFFER, already applied locally. Not again before bv_set_answer.
void bv_create_offer(BvEngine* engine);

void bv_set_answer(BvEngine* engine, const char* sdp);

// May come before the answer.
void bv_add_candidate(BvEngine* engine, const char* mid, int32_t line, const char* candidate);

// The playback volume of a remote audio track, from 0 to 2.
void bv_set_track_volume(BvEngine* engine, const char* track, float volume);

// The commands below need no connection and are kept across them.

void bv_set_muted(BvEngine* engine, bool muted);

// Silences every remote audio track.
void bv_set_deafened(BvEngine* engine, bool deafened);

void bv_set_noise_suppression(BvEngine* engine, BvNoiseSuppression suppression);

// Automatic lets speech through; otherwise what is at or above the threshold, in dBFS (-100 to 0).
void bv_set_input_sensitivity(BvEngine* engine, bool automatic, float threshold_db);

// Both are answered by BV_EVENT_AUDIO_DEVICES or BV_EVENT_ERROR with `request`, which is not 0.
void bv_list_audio_devices(BvEngine* engine, BvAudioKind kind, uint64_t request);
void bv_select_audio_device(BvEngine* engine, BvAudioKind kind, const char* name, uint64_t request);

#ifdef __cplusplus
}
#endif

#endif
