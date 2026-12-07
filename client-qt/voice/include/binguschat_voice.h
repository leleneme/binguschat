// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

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

typedef enum BvNoiseSuppression {
    BV_NOISE_SUPPRESSION_OFF = 0,
    // Noise is kept 15 dB down instead of removed: more natural on hard noise.
    BV_NOISE_SUPPRESSION_LOW = 1,
    BV_NOISE_SUPPRESSION_HIGH = 2,
} BvNoiseSuppression;

typedef enum BvMicrophoneCheck {
    BV_MICROPHONE_CHECK_OFF = 0,
    // Microphone level events, with no call needed.
    BV_MICROPHONE_CHECK_METER = 1,
    // The same, and the microphone played back as a call would send it.
    BV_MICROPHONE_CHECK_LISTEN = 2,
} BvMicrophoneCheck;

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
    BV_ERROR_SUBSCRIBE_FAILED = 7,
    BV_ERROR_PERMISSION_DENIED = 8,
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
    // A published track was muted or unmuted by its sender. Uses data.track.
    BV_EVENT_TRACK_MUTED = 13,
    // The size a video track is sent at changed. Uses data.track.
    BV_EVENT_TRACK_RESIZED = 14,
    // The applications playing sound, while bv_watch_shareable_apps is on. Uses data.shareable_apps.
    BV_EVENT_SHAREABLE_APPS = 15,
    // Every 50 ms while the microphone is checked. Uses data.microphone_level.
    BV_EVENT_MICROPHONE_LEVEL = 16,
} BvEventKind;

typedef struct BvAudioDevice {
    const char* name;
    int32_t index;
} BvAudioDevice;

// An application playing sound. The key identifies it across its streams and processes; the icon is
// a freedesktop icon name, or empty.
typedef struct BvApp {
    const char* key;
    const char* name;
    const char* icon;
} BvApp;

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
            bool muted;
            // The size the sender publishes video at, 0 when unknown or not video.
            uint32_t width;
            uint32_t height;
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
            // The track the error is about (publish, permission and subscribe errors), or
            // BV_SOURCE_UNKNOWN.
            BvTrackSource source;
        } error;
        struct {
            // Sorted by name; never this process.
            const BvApp* apps;
            size_t count;
        } shareable_apps;
        struct {
            // The loudest level since the last event in dBFS, -100 to 0, after noise
            // suppression and before the gate.
            float level_db;
            // Whether the gate let any of it through.
            bool open;
        } microphone_level;
    } data;
} BvEvent;

typedef void (*BvEventCallback)(void* user, const BvEvent* event);

// A decoded frame of a watched video track, owned by whoever received it until
// bv_video_frame_free. Frames come from a small pool inside the decoder: keep only the newest.
typedef struct BvVideoFrame BvVideoFrame;

// Called for every frame of a watched track, from engine threads, possibly several at once (one
// per track). It owns `frame`. Same rules as the event callback: return quickly, call no bv_
// function other than the frame ones.
typedef void (*BvVideoCallback)(void* user, const char* identity, BvTrackSource source, BvVideoFrame* frame);

// Creates an engine. Returns NULL on failure or when callback is NULL; `video` may be NULL, and
// then no track is ever watched. `user` is passed back to every callback and is used from engine
// threads.
BvEngine* bv_engine_new(BvEventCallback callback, BvVideoCallback video, void* user);

// Leaves the room and stops every engine thread. No callback runs after it returns, and events
// still queued are dropped. Frames already handed over stay valid until freed. Not callable from
// a callback.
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

// Applies to the microphone at once, in a call or not. High by default.
void bv_set_noise_suppression(BvEngine* engine, BvNoiseSuppression suppression);

// Which microphone sound is sent: with `automatic`, only speech; otherwise only sound at or above
// `threshold_db` (dBFS, -100 to 0; -100 sends everything). Automatic by default.
void bv_set_input_sensitivity(BvEngine* engine, bool automatic, float threshold_db);

// Starts or stops checking the microphone, which opens it even outside a call. A failure is an error
// event carrying `request`. Listening turns echo cancellation off until the check stops, so it is
// meant for headphones and outside calls.
void bv_set_microphone_check(BvEngine* engine, BvMicrophoneCheck mode, uint64_t request);

// Asks for the audio devices of a kind; answered by an audio devices event or an error carrying
// `request`, which the caller picks and should not be 0.
void bv_audio_devices(BvEngine* engine, BvAudioKind kind, uint64_t request);

// Uses the device with exactly this name, live if the microphone or playout is running; answered
// like bv_audio_devices, by the list once the device is in use. Device names, not indexes,
// identify devices across runs.
void bv_select_audio_device(BvEngine* engine, BvAudioKind kind, const char* name, uint64_t request);

// Video (voice client spec §5).

typedef enum BvPixelFormat {
    // Planes Y, U and V.
    BV_PIXEL_I420 = 1,
    // Planes Y and interleaved UV.
    BV_PIXEL_NV12 = 2,
    // One plane, bytes Y0 U Y1 V.
    BV_PIXEL_YUY2 = 3,
    // One plane, bytes U Y0 V Y1.
    BV_PIXEL_UYVY = 4,
    // One plane, bytes B G R A in memory; A is ignored.
    BV_PIXEL_BGRA = 5,
    // One plane, bytes R G B A in memory; A is ignored.
    BV_PIXEL_RGBA = 6,
} BvPixelFormat;

// A captured frame, read only during bv_push_camera_frame or bv_push_screen_frame. Unused planes are NULL.
typedef struct BvFrameInput {
    BvPixelFormat format;
    uint32_t width;
    uint32_t height;
    const uint8_t* planes[3];
    int32_t strides[3];
    // Clockwise degrees the frame must be turned to show upright: 0, 90, 180 or 270.
    int32_t rotation;
    // Capture time in microseconds on a monotonic clock, or 0 for now.
    int64_t timestamp_us;
} BvFrameInput;

typedef struct BvCameraOptions {
    // The largest layer sent; smaller layers are derived from it. Larger frames are
    // scaled down to fit, keeping their aspect. 0 means 1280x720.
    uint32_t width;
    uint32_t height;
    // 0 means 30.
    uint32_t fps;
} BvCameraOptions;

typedef enum BvVideoQuality {
    BV_VIDEO_LOW = 0,
    BV_VIDEO_MEDIUM = 1,
    BV_VIDEO_HIGH = 2,
} BvVideoQuality;

// Publishes the camera, or stops publishing it. The choice is kept, like mute: set before joining,
// the camera is published once connected, and it is published again after a reconnect. Publishing
// is answered by a track published event for the local identity with BV_SOURCE_CAMERA, or an
// error (BV_ERROR_PERMISSION_DENIED without the token's camera grant, BV_ERROR_PUBLISH_FAILED).
// `options` may be NULL for the defaults; it is read during the call.
void bv_set_camera(BvEngine* engine, bool enabled, const BvCameraOptions* options);

// Hands a captured frame to the camera track, converting it to I420 during the call. Never blocks
// on the network or the encoder, and is callable from any thread except the callbacks. Returns
// false when the frame was not taken (the camera is not published, or the frame is invalid).
bool bv_push_camera_frame(BvEngine* engine, const BvFrameInput* frame);

typedef struct BvScreenOptions {
    // Larger frames are scaled down to this height, keeping their aspect. 0 sends the screen's own size.
    uint32_t max_height;
    // 0 means 30.
    uint32_t fps;
    // 0 means 5000.
    uint32_t kbps;
    // Keeps the frame rate rather than the sharpness when the encoder or the network cannot keep up.
    bool motion;
} BvScreenOptions;

// Publishes the screen, or stops publishing it, like bv_set_camera: kept across reconnects, answered
// by a track published event with BV_SOURCE_SCREEN or an error. Sent as one layer, without simulcast.
// `options` may be NULL for the defaults; it is read during the call.
void bv_set_screen(BvEngine* engine, bool enabled, const BvScreenOptions* options);

// Hands a captured frame to the screen track, like bv_push_camera_frame.
bool bv_push_screen_frame(BvEngine* engine, const BvFrameInput* frame);

// While watching, the applications playing sound are sent as a shareable apps event at once and on
// every change. An empty list when they cannot be known (Linux with PipeWire only, so far).
void bv_watch_shareable_apps(BvEngine* engine, bool watching);

typedef struct BvScreenAudioOptions {
    // Every application but this one, also those that start playing later; `apps` is ignored.
    bool all;
    // Keys from the shareable apps event.
    const char* const* apps;
    size_t count;
    // Stereo Opus. 0 means 128.
    uint32_t kbps;
} BvScreenAudioOptions;

// Publishes what the chosen applications play, mixed, or stops publishing it, like bv_set_screen:
// kept across reconnects, answered by a track published event with BV_SOURCE_SCREEN_AUDIO or an
// error (also BV_ERROR_DEVICE_FAILED when the applications cannot be captured). Choosing other
// applications while published changes what is heard without publishing again. `options` may be NULL
// for every application at the default bitrate; it is read during the call.
void bv_set_screen_audio(BvEngine* engine, bool enabled, const BvScreenAudioOptions* options);

// Subscribes to a participant's camera or screen at a quality, now or as soon as it is published,
// and delivers its frames to the video callback. Watching again changes the quality. Kept across
// reconnects until bv_unwatch_video or the end of the session. A failed subscription is reported
// as BV_ERROR_SUBSCRIBE_FAILED.
void bv_watch_video(BvEngine* engine, const char* identity, BvTrackSource source, BvVideoQuality quality);

// Unsubscribes. Frames already decoded may still arrive briefly.
void bv_unwatch_video(BvEngine* engine, const char* identity, BvTrackSource source);

// A participant's screen audio is received only while their screen is watched, at this volume:
// 0 silences it, 1 (the default) leaves it as sent, up to 2 doubles it. Kept for the engine's life.
void bv_set_screen_volume(BvEngine* engine, const char* identity, float volume);

typedef struct BvI420 {
    const uint8_t* y;
    const uint8_t* u;
    const uint8_t* v;
    int32_t stride_y;
    int32_t stride_u;
    int32_t stride_v;
    uint32_t width;
    uint32_t height;
    // Clockwise degrees the frame must be turned to show upright.
    int32_t rotation;
    int64_t timestamp_us;
} BvI420;

// The frame's planes, valid until bv_video_frame_free. Callable from any thread.
BvI420 bv_video_frame_i420(const BvVideoFrame* frame);

// Callable from any thread, also after bv_engine_free.
void bv_video_frame_free(BvVideoFrame* frame);

#ifdef __cplusplus
}
#endif

#endif
