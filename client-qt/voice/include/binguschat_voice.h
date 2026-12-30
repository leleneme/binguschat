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

// The media engine: one WebRTC connection at a time, the microphone, the speakers and video.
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

typedef enum BvMicrophoneCheck {
    BV_MICROPHONE_CHECK_OFF = 0,
    BV_MICROPHONE_CHECK_METER = 1,
    // Also plays the microphone back as a call would send it, with echo cancellation off.
    BV_MICROPHONE_CHECK_LISTEN = 2,
} BvMicrophoneCheck;

typedef enum BvVideoSource {
    BV_VIDEO_CAMERA = 0,
    BV_VIDEO_SCREEN = 1,
} BvVideoSource;

typedef enum BvPixelFormat {
    BV_PIXEL_I420 = 1,
    BV_PIXEL_NV12 = 2,
    // Bytes Y0 U Y1 V.
    BV_PIXEL_YUY2 = 3,
    // Bytes U Y0 V Y1.
    BV_PIXEL_UYVY = 4,
    // Bytes B G R A in memory.
    BV_PIXEL_BGRA = 5,
    // Bytes R G B A in memory.
    BV_PIXEL_RGBA = 6,
} BvPixelFormat;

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
    // The size a remote video track arrives at, upright: at first and on every change.
    BV_EVENT_VIDEO_SIZE = 8,
    // Every 50 ms while the microphone is checked.
    BV_EVENT_MICROPHONE_LEVEL = 9,
} BvEventKind;

// The media section a local track is sent in.
typedef struct BvTrackSection {
    const char* track;
    const char* mid;
} BvTrackSection;

typedef struct BvEvent {
    BvEventKind kind;

    // The connection the event is about, as given to bv_open; 0 for devices and the
    // microphone check.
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
            const char* track;
            uint32_t width;
            uint32_t height;
        } video_size;

        struct {
            // The loudest since the last one, in dBFS (-100 to 0), after processing.
            float level_db;
            // Whether the input sensitivity let anything through.
            bool open;
        } microphone_level;

        struct {
            // The device or microphone check command that failed, or 0.
            uint64_t request;
            BvErrorCode code;
            const char* message;
        } error;
    } data;
} BvEvent;

// Called on one engine thread, in order. Everything in the event is valid only during the call. It
// must not block or call back into the engine.
typedef void (*BvEventCallback)(void* user, const BvEvent* event);

// A decoded frame, owned by whoever received it until bv_frame_free. Decoders reuse a small pool of
// them: keep only the newest.
typedef struct BvFrame BvFrame;

typedef struct BvFramePlanes {
    const uint8_t* y;
    const uint8_t* u;
    const uint8_t* v;
    int32_t stride_y;
    int32_t stride_u;
    int32_t stride_v;
    uint32_t width;
    uint32_t height;

    // Clockwise degrees the frame must be turned to show upright: 0, 90, 180 or 270.
    int32_t rotation;
    int64_t timestamp_us;
} BvFramePlanes;

// Valid until bv_frame_free. Both are callable from any thread, also after bv_engine_free.
BvFramePlanes bv_frame_planes(const BvFrame* frame);
void bv_frame_free(BvFrame* frame);

// Called with every frame of a remote video track, and owns `frame`. It runs on engine threads,
// several at once for different tracks, and may come before the track's added event. Same rules as
// the event callback, except that it may call the frame functions.
typedef void (*BvFrameCallback)(void* user, const char* track, BvFrame* frame);

typedef enum BvLogLevel {
    BV_LOG_INFO = 0,
    BV_LOG_WARNING = 1,
} BvLogLevel;

// Called on any thread, several at once. `message` is valid during the call.
typedef void (*BvLogCallback)(BvLogLevel level, const char* message);

// For every engine of the process; set it before the first one. NULL drops the messages.
void bv_set_log(BvLogCallback callback);

// False when the engine was built without it.
bool bv_hardware_encoding_supported(void);

// NULL when libwebrtc could not start.
BvEngine* bv_engine_new(BvEventCallback callback, BvFrameCallback frames, void* user);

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

// Adds the sound of bv_push_screen_audio, sent once negotiated as stereo Opus, unprocessed and without
// pausing for silence. `track` is the caller's ID for it. Adding another replaces it.
void bv_add_screen_audio(BvEngine* engine, const char* track, uint32_t kbps);

// Without negotiating again.
void bv_set_screen_audio_bitrate(BvEngine* engine, const char* track, uint32_t kbps);

#define BV_SCREEN_AUDIO_RATE 48000
#define BV_SCREEN_AUDIO_FRAME 480

// 10 ms of sound: BV_SCREEN_AUDIO_FRAME interleaved stereo pairs, read only during the call. From one
// thread at a time; it never waits on the network. False when there is no such track.
bool bv_push_screen_audio(BvEngine* engine, const int16_t* samples);

// One size a video track is sent at.
typedef struct BvVideoLayer {
    // How many times smaller than the largest one: 1 or more.
    uint32_t divisor;
    uint32_t kbps;
} BvVideoLayer;

typedef struct BvVideoOptions {
    // Larger frames are scaled down to fit once upright, keeping their aspect. 0 is no limit.
    uint32_t max_width;
    uint32_t max_height;
    uint32_t fps;

    // Keeps the frame rate rather than the sharpness when the encoder or the network cannot keep up.
    bool motion;

    // From the smallest, at most 3. Several are sent as simulcast, named "q", "h" and "f" in order.
    const BvVideoLayer* layers;
    size_t layer_count;
} BvVideoOptions;

// Adds the camera or the screen, sent once negotiated. `track` is the caller's ID for it. One track
// per source: adding another replaces it.
void bv_add_video(BvEngine* engine, BvVideoSource source, const char* track, const BvVideoOptions* options);

// Changes how a video track is sent, without negotiating again. As many layers as it was added with.
void bv_update_video(BvEngine* engine, const char* track, const BvVideoOptions* options);

// Which layers are sent, by bit from the smallest; all of them at first. 0 sends nothing.
void bv_set_video_layers(BvEngine* engine, const char* track, uint32_t active);

// A captured frame, read only during the call. Unused planes are NULL.
typedef struct BvFrameInput {
    BvPixelFormat format;
    uint32_t width;
    uint32_t height;
    const uint8_t* planes[3];
    int32_t strides[3];

    // As in BvFramePlanes.
    int32_t rotation;

    // Capture time on a monotonic clock, or 0 for now.
    int64_t timestamp_us;
} BvFrameInput;

// Hands a frame to the track of a source, on the calling thread; it never waits on the network or
// the encoder. False when it was not taken: there is no such track, or the frame is not valid.
bool bv_push_frame(BvEngine* engine, BvVideoSource source, const BvFrameInput* frame);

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

// Whether a shared screen may be encoded on the GPU, which it is by default where one can. It applies to
// a screen that is being shared too.
void bv_set_hardware_encoding(BvEngine* engine, bool enabled);

// Opens the microphone, also without a connection, and reports its level until turned off. A failure is
// an error with `request`, and leaves the check off. It works next to a connection, except LISTEN.
void bv_set_microphone_check(BvEngine* engine, BvMicrophoneCheck mode, uint64_t request);

// Both are answered by BV_EVENT_AUDIO_DEVICES or BV_EVENT_ERROR with `request`, which is not 0.
void bv_list_audio_devices(BvEngine* engine, BvAudioKind kind, uint64_t request);
void bv_select_audio_device(BvEngine* engine, BvAudioKind kind, const char* name, uint64_t request);

#ifdef __cplusplus
}
#endif

#endif
