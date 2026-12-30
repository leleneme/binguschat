// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "connection.hpp"

#include "engine.hpp"
#include "video_codecs.hpp"

#include "media/base/codec.h"
#include "media/base/media_constants.h"
#include "pc/session_description.h"

#include <algorithm>
#include <utility>

namespace binguschat::voice {

namespace {

    constexpr const char* RIDS[] = { "q", "h", "f" };

    // As LiveKit's SDKs choose it: no hint for little video, and cameras start gently.
    constexpr int MIN_START_KBPS = 300;
    constexpr int MAX_CAMERA_START_KBPS = 1000;

    void apply(webrtc::RtpEncodingParameters& encoding, const BvVideoLayer& layer, uint32_t fps)
    {
        encoding.scale_resolution_down_by = layer.divisor;
        encoding.max_bitrate_bps = static_cast<int>(std::min<uint32_t>(layer.kbps, 1'000'000) * 1000);
        encoding.max_framerate = fps;
    }

    webrtc::DegradationPreference preference(const VideoOptions& options)
    {
        return options.motion ? webrtc::DegradationPreference::MAINTAIN_FRAMERATE
                              : webrtc::DegradationPreference::MAINTAIN_RESOLUTION;
    }

} // namespace

void Connection::add_video(webrtc::PeerConnectionFactoryInterface& factory, BvVideoSource kind,
    const std::string& track, webrtc::scoped_refptr<VideoSource> source, const VideoOptions& options)
{
    std::erase_if(local_videos_, [&](const LocalVideo& video) {
        if (video.kind != kind && video.track->id() != track) {
            return false;
        }

        stop_sending(video);
        return true;
    });

    auto created = factory.CreateVideoTrack(source, track);

    webrtc::RtpTransceiverInit init;
    init.direction = webrtc::RtpTransceiverDirection::kSendOnly;
    init.stream_ids = { track };

    for (size_t i = 0; i < options.layers.size(); ++i) {
        webrtc::RtpEncodingParameters encoding;
        apply(encoding, options.layers[i], options.fps);

        if (options.layers.size() > 1) {
            encoding.rid = RIDS[i];
        }

        init.send_encodings.push_back(std::move(encoding));
    }

    auto added = peer_->AddTransceiver(created, init);

    if (!added.ok()) {
        fail(added.error().message());
        return;
    }

    local_videos_.push_back({ kind, std::move(source), std::move(created), added.MoveValue(), options.layers.size() });
    const LocalVideo& video = local_videos_.back();

    auto codecs = video_send_codecs(factory);
    const webrtc::RTCError error = video.transceiver->SetCodecPreferences(codecs);

    if (!error.ok() || !set_encodings(video, options)) {
        fail(error.ok() ? "could not set up the video sender" : error.message());
    }
}

bool Connection::set_encodings(const LocalVideo& video, const VideoOptions& options)
{
    const auto sender = video.transceiver->sender();
    webrtc::RtpParameters parameters = sender->GetParameters();

    // A server that takes no simulcast leaves only the lowest layers here.
    for (size_t i = 0; i < std::min(parameters.encodings.size(), options.layers.size()); ++i) {
        apply(parameters.encodings[i], options.layers[i], options.fps);
    }

    parameters.degradation_preference = preference(options);

    return sender->SetParameters(parameters).ok();
}

void Connection::update_video(const std::string& track, const VideoOptions& options)
{
    const LocalVideo* video = local_video(track);

    if (!video) {
        return;
    }

    if (options.layers.size() != video->layers || !set_encodings(*video, options)) {
        engine_.emit_error(id_, 0, BV_ERROR_INVALID_ARGUMENT, "the video track cannot be changed that way");
        return;
    }

    video->source->configure(options);
}

void Connection::set_video_layers(const std::string& track, uint32_t active)
{
    const LocalVideo* video = local_video(track);

    if (!video) {
        return;
    }

    const auto sender = video->transceiver->sender();
    webrtc::RtpParameters parameters = sender->GetParameters();

    for (size_t i = 0; i < parameters.encodings.size(); ++i) {
        parameters.encodings[i].active = (active >> i & 1) != 0;
    }

    const webrtc::RTCError error = sender->SetParameters(parameters);

    if (!error.ok()) {
        engine_.emit_error(id_, 0, BV_ERROR_INVALID_ARGUMENT, error.message());
    }
}

Connection::LocalVideo* Connection::local_video(const std::string& track)
{
    const auto found = std::find_if(local_videos_.begin(), local_videos_.end(),
        [&](const LocalVideo& video) { return video.track->id() == track; });

    return found == local_videos_.end() ? nullptr : &*found;
}

void Connection::stop_sending(const LocalVideo& video)
{
    const webrtc::RTCError error = peer_->RemoveTrackOrError(video.transceiver->sender());

    if (!error.ok()) {
        fail(error.message());
    }
}

void Connection::add_video_receiver(webrtc::scoped_refptr<webrtc::RtpTransceiverInterface> transceiver)
{
    auto sink = std::make_unique<VideoSink>(engine_.frame_callback(), engine_.user(),
        [&engine = engine_, serial = serial_] {
            engine.post_to(serial, [](Connection& self) { self.report_video_sizes(); });
        });

    auto track = transceiver->receiver()->track();
    static_cast<webrtc::VideoTrackInterface*>(track.get())->AddOrUpdateSink(sink.get(), webrtc::VideoSinkWants());

    video_receivers_.push_back({ std::move(transceiver), std::move(sink) });
}

// Only of tracks already reported as added; answer_applied calls this for the rest.
void Connection::report_video_sizes()
{
    for (Receiver& receiver : video_receivers_) {
        const VideoSink::State state = receiver.sink->state();
        const auto mid = receiver.transceiver->mid();
        const auto remote = mid ? remote_tracks_.find(*mid) : remote_tracks_.end();

        if (state.width == 0 || remote == remote_tracks_.end() || remote->second.track != state.track
            || (state.width == receiver.width && state.height == receiver.height)) {
            continue;
        }

        receiver.width = state.width;
        receiver.height = state.height;

        BvEvent event { };
        event.kind = BV_EVENT_VIDEO_SIZE;
        event.connection = id_;
        event.data.video_size = { state.track.c_str(), state.width, state.height };
        engine_.emit(event);
    }
}

void Connection::choose_start_bitrate()
{
    int kbps = 0;
    bool screen = false;

    for (const LocalVideo& video : local_videos_) {
        screen = screen || video.kind == BV_VIDEO_SCREEN;

        for (const auto& encoding : video.transceiver->sender()->GetParameters().encodings) {
            kbps += encoding.max_bitrate_bps.value_or(0) / 1000;
        }
    }

    start_chosen_ = true;

    if (kbps >= MIN_START_KBPS) {
        const int start = kbps * 9 / 10;
        start_kbps_ = screen ? start : std::min(start, MAX_CAMERA_START_KBPS);
    }
}

void Connection::add_start_bitrate(
    webrtc::SessionDescription& description, webrtc::RtpTransceiverDirection sending) const
{
    if (!start_kbps_) {
        return;
    }

    for (webrtc::ContentInfo& content : description.contents()) {
        webrtc::MediaContentDescription* media = content.media_description();

        // Only where this side sends: on a receiving section it stops the decoder.
        if (media->type() != webrtc::MediaType::VIDEO || media->direction() != sending) {
            continue;
        }

        std::vector<webrtc::Codec> codecs = media->codecs();

        for (webrtc::Codec& codec : codecs) {
            if (codec.name == "H264" || codec.name == "VP8") {
                codec.SetParam(webrtc::kCodecParamStartBitrate, *start_kbps_);
            }
        }

        media->set_codecs(codecs);
    }
}

} // namespace binguschat::voice
