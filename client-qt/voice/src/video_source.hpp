// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat_voice.h"

#include "api/media_stream_interface.h"
#include "api/notifier.h"
#include "api/scoped_refptr.h"
#include "api/video/i420_buffer.h"
#include "api/video/video_rotation.h"
#include "media/base/video_adapter.h"
#include "media/base/video_broadcaster.h"
#include "rtc_base/timestamp_aligner.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace binguschat::voice {

// BvVideoOptions, owned.
struct VideoOptions {
    uint32_t max_width = 0;
    uint32_t max_height = 0;
    uint32_t fps = 0;
    bool motion = false;
    std::vector<BvVideoLayer> layers;
};

// Nothing when the options are not valid.
std::optional<VideoOptions> video_options(const BvVideoOptions* options);

// The frames of one local video track. push() may be called from any thread.
class VideoSource : public webrtc::Notifier<webrtc::VideoTrackSourceInterface> {
public:
    explicit VideoSource(bool screencast);

    void configure(const VideoOptions& options);
    bool push(const BvFrameInput& frame);

    SourceState state() const override { return kLive; }
    bool remote() const override { return false; }
    bool is_screencast() const override { return screencast_; }
    std::optional<bool> needs_denoising() const override { return false; }
    bool GetStats(Stats*) override { return false; }

    void AddOrUpdateSink(webrtc::VideoSinkInterface<webrtc::VideoFrame>* sink, const webrtc::VideoSinkWants& wants) override;
    void RemoveSink(webrtc::VideoSinkInterface<webrtc::VideoFrame>* sink) override;
    void RequestRefreshFrame() override;
    void ProcessConstraints(const webrtc::VideoTrackSourceConstraints& constraints) override;

    bool SupportsEncodedOutput() const override { return false; }
    void GenerateKeyFrame() override { }
    void AddEncodedSink(webrtc::VideoSinkInterface<webrtc::RecordableEncodedFrame>*) override { }
    void RemoveEncodedSink(webrtc::VideoSinkInterface<webrtc::RecordableEncodedFrame>*) override { }

private:
    webrtc::scoped_refptr<webrtc::I420Buffer> to_i420(const BvFrameInput& frame);
    void deliver_last(int64_t timestamp_us);

    const bool screencast_;
    std::atomic<uint64_t> bounds_ { 0 };

    std::mutex scratch_mutex_;
    webrtc::scoped_refptr<webrtc::I420Buffer> scratch_;

    // Keeps frames in order, and guards what follows.
    std::mutex mutex_;
    webrtc::VideoBroadcaster broadcaster_;
    webrtc::VideoAdapter adapter_ { 2 };
    webrtc::TimestampAligner aligner_;
    std::vector<const void*> sinks_;

    // Sent again to whoever starts to need it, as a still screen brings no new one.
    webrtc::scoped_refptr<webrtc::I420Buffer> last_;
    webrtc::VideoRotation rotation_ = webrtc::kVideoRotation_0;
};

// The local video tracks of the open connection, as bv_push_frame sees them.
struct VideoInputs {
    struct Input {
        std::string track;
        webrtc::scoped_refptr<VideoSource> source;
    };

    std::mutex mutex;
    bool open = false;

    // By BvVideoSource.
    Input inputs[2];
};

} // namespace binguschat::voice
