// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BINGUSCHAT_VOICE_H
#define BINGUSCHAT_VOICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Voice engine. Every command returns at once and is safe to call from any thread; the outcome
// arrives as an event. Events are delivered one at a time, in order, from an engine thread.
//
// The callback must return quickly, and must not call any bv_ function: copy what it needs and
// hand it to another thread. In particular bv_engine_free must never be called from it.
// The engine holds no lock while the callback runs.

typedef struct BvEngine BvEngine;

typedef enum BvAudioKind {
    BV_AUDIO_INPUT = 0,
    BV_AUDIO_OUTPUT = 1,
} BvAudioKind;

typedef enum BvTrackSource {
    BV_SOURCE_UNKNOWN = 0,
    BV_SOURCE_MICROPHONE = 1,
    BV_SOURCE_CAMERA = 2,
    BV_SOURCE_SCREEN = 3,
    BV_SOURCE_SCREEN_AUDIO = 4,
} BvTrackSource;

typedef enum BvErrorCode {
    BV_ERROR_CONNECT_FAILED = 1,
    BV_ERROR_PUBLISH_FAILED = 2,
    BV_ERROR_AUDIO_UNAVAILABLE = 3,
    BV_ERROR_DEVICE_NOT_FOUND = 4,
    BV_ERROR_DEVICE_FAILED = 5,
    BV_ERROR_INVALID_ARGUMENT = 6,
} BvErrorCode;

typedef enum BvEventKind {
    // The room was joined.
    BV_EVENT_CONNECTED = 1,
    // The session ended: after bv_disconnect, a failed connect (preceded by an error event), or
    // when the server ended it. data.disconnected.reason is a short code: client, connect_failed,
    // connection_lost, duplicate_identity (joined from another device), participant_removed,
    // room_deleted, server_shutdown, or another snake_case code.
    BV_EVENT_DISCONNECTED = 2,
    // The connection dropped and is being restored; the session stays open.
    BV_EVENT_RECONNECTING = 3,
    // The connection was restored.
    BV_EVENT_RECONNECTED = 4,
    // Another participant is in the room, including those already there on joining.
    // Uses data.participant.
    BV_EVENT_PARTICIPANT_JOINED = 5,
    BV_EVENT_PARTICIPANT_LEFT = 6,
    // A participant, the local one included, published or stopped publishing a track.
    // Uses data.track.
    BV_EVENT_TRACK_PUBLISHED = 7,
    BV_EVENT_TRACK_UNPUBLISHED = 8,
    // Who is speaking now; empty when nobody is. Uses data.active_speakers.
    BV_EVENT_ACTIVE_SPEAKERS = 9,
    // Level of the local microphone, 0 to 1, about ten times a second while it is published and
    // not muted, and once at 0 after it goes silent. Uses data.local_audio_level.
    BV_EVENT_LOCAL_AUDIO_LEVEL = 10,
    // The answer to bv_audio_devices, and sent again after a successful bv_select_audio_device.
    // Uses data.audio_devices.
    BV_EVENT_AUDIO_DEVICES = 11,
    // A command or the connection failed. Uses data.error.
    BV_EVENT_ERROR = 12,
} BvEventKind;

typedef struct BvAudioDevice {
    const char* name;
    int32_t index;
} BvAudioDevice;

// Strings and arrays inside an event are valid only during the callback.
typedef struct BvEvent {
    BvEventKind kind;
    union {
        struct {
            const char* reason;
        } disconnected;
        struct {
            const char* identity;
        } participant;
        struct {
            const char* identity;
            BvTrackSource source;
        } track;
        struct {
            const char* const* identities;
            size_t count;
        } active_speakers;
        struct {
            float level;
        } local_audio_level;
        struct {
            // The request of the command this answers, 0 for none.
            uint64_t request;
            BvAudioKind kind;
            const BvAudioDevice* devices;
            size_t count;
            // Index of the device in use, or -1 when unknown.
            int32_t current;
        } audio_devices;
        struct {
            // The request of the device command this answers, 0 for none.
            uint64_t request;
            BvErrorCode code;
            const char* message;
        } error;
    } data;
} BvEvent;

typedef void (*BvEventCallback)(void* user, const BvEvent* event);

// Creates an engine. Returns NULL on failure or when callback is NULL. `user` is passed back
// to every callback and is used from engine threads.
BvEngine* bv_engine_new(BvEventCallback callback, void* user);

// Leaves the room and stops every engine thread. No callback runs after it returns, and events
// still queued are dropped. Not callable from the callback.
void bv_engine_free(BvEngine* engine);

// Joins the room with a token from the guild. Connecting again replaces the current session
// without a disconnected event. Once joined, the microphone is published if the token allows.
void bv_connect(BvEngine* engine, const char* url, const char* token);

// Leaves the room; answered by a disconnected event with reason "client".
void bv_disconnect(BvEngine* engine);

// Mutes the published microphone, for the others too. The state is kept across sessions.
void bv_set_microphone_muted(BvEngine* engine, bool muted);

// Stops playing what the others say. The state is kept across sessions.
void bv_set_deafened(BvEngine* engine, bool deafened);

// Asks for the audio devices of a kind; answered by an audio devices event or an error carrying
// `request`, which the caller picks and should not be 0.
void bv_audio_devices(BvEngine* engine, BvAudioKind kind, uint64_t request);

// Uses the device with exactly this name, live if the microphone or playout is running; answered
// like bv_audio_devices, by the list once the device is in use. Device names, not indexes,
// identify devices across runs.
void bv_select_audio_device(BvEngine* engine, BvAudioKind kind, const char* name, uint64_t request);

// Audio processing; each is on by default.
void bv_set_echo_cancellation(BvEngine* engine, bool enabled);
void bv_set_noise_suppression(BvEngine* engine, bool enabled);
void bv_set_auto_gain_control(BvEngine* engine, bool enabled);

#ifdef __cplusplus
}
#endif

#endif
