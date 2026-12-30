// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "connection.hpp"

#include "engine.hpp"

#include "api/audio_options.h"
#include "api/make_ref_counted.h"
#include "api/set_local_description_observer_interface.h"
#include "api/set_remote_description_observer_interface.h"
#include "media/base/codec.h"
#include "pc/session_description.h"

#include <cstdio>
#include <functional>
#include <utility>

namespace binguschat::voice {

namespace {

    class CreateObserver : public webrtc::CreateSessionDescriptionObserver {
    public:
        using Done = std::function<void(std::unique_ptr<webrtc::SessionDescriptionInterface>, webrtc::RTCError)>;

        explicit CreateObserver(Done done)
            : done_(std::move(done))
        {
        }

        void OnSuccess(webrtc::SessionDescriptionInterface* description) override
        {
            done_(std::unique_ptr<webrtc::SessionDescriptionInterface>(description), webrtc::RTCError::OK());
        }

        void OnFailure(webrtc::RTCError error) override { done_(nullptr, std::move(error)); }

    private:
        Done done_;
    };

    class LocalObserver : public webrtc::SetLocalDescriptionObserverInterface {
    public:
        explicit LocalObserver(std::function<void(webrtc::RTCError)> done)
            : done_(std::move(done))
        {
        }

        void OnSetLocalDescriptionComplete(webrtc::RTCError error) override { done_(std::move(error)); }

    private:
        std::function<void(webrtc::RTCError)> done_;
    };

    class RemoteObserver : public webrtc::SetRemoteDescriptionObserverInterface {
    public:
        explicit RemoteObserver(std::function<void(webrtc::RTCError)> done)
            : done_(std::move(done))
        {
        }

        void OnSetRemoteDescriptionComplete(webrtc::RTCError error) override { done_(std::move(error)); }

    private:
        std::function<void(webrtc::RTCError)> done_;
    };

    // Every audio track is stereo Opus with retransmissions. In our description this asks to receive it,
    // in the remote one it makes us send it; libwebrtc offers neither by itself.
    void prefer_stereo_opus(webrtc::SessionDescription& description)
    {
        for (webrtc::ContentInfo& content : description.contents()) {
            webrtc::MediaContentDescription* media = content.media_description();

            if (media->type() != webrtc::MediaType::AUDIO) {
                continue;
            }

            std::vector<webrtc::Codec> codecs = media->codecs();

            for (webrtc::Codec& codec : codecs) {
                if (codec.name == "opus") {
                    codec.SetParam("stereo", "1");
                    codec.SetParam("sprop-stereo", "1");
                    codec.AddFeedbackParam(webrtc::FeedbackParam("nack"));
                }
            }

            media->set_codecs(codecs);
        }
    }

    // Screen sound is sent through quiet parts too, whatever the server asks for.
    void forbid_dtx(webrtc::SessionDescription& description, const std::string& mid)
    {
        for (webrtc::ContentInfo& content : description.contents()) {
            if (content.mid() != mid) {
                continue;
            }

            webrtc::MediaContentDescription* media = content.media_description();
            std::vector<webrtc::Codec> codecs = media->codecs();

            for (webrtc::Codec& codec : codecs) {
                codec.RemoveParam("usedtx");
            }

            media->set_codecs(codecs);
        }
    }

    // Without its content, which holds addresses.
    void drop_candidate()
    {
        std::fputs("binguschat voice: dropped an ICE candidate\n", stderr);
    }

} // namespace

Connection::Connection(Engine& engine, uint64_t id, uint64_t serial)
    : engine_(engine)
    , id_(id)
    , serial_(serial)
{
}

Connection::~Connection()
{
    // Removing a sink waits for the frame callback it is in.
    for (Receiver& receiver : video_receivers_) {
        auto track = receiver.transceiver->receiver()->track();
        static_cast<webrtc::VideoTrackInterface*>(track.get())->RemoveSink(receiver.sink.get());
    }

    if (peer_) {
        peer_->Close();
    }
}

bool Connection::open(webrtc::PeerConnectionFactoryInterface& factory,
    const webrtc::PeerConnectionInterface::RTCConfiguration& configuration)
{
    auto created = factory.CreatePeerConnectionOrError(configuration, webrtc::PeerConnectionDependencies(this));

    if (!created.ok()) {
        fail(created.error().message());
        return false;
    }

    peer_ = created.MoveValue();

    return true;
}

void Connection::add_microphone(webrtc::PeerConnectionFactoryInterface& factory, const std::string& track)
{
    if (microphone_) {
        return;
    }

    webrtc::AudioOptions options;
    options.echo_cancellation = true;
    options.auto_gain_control = true;
    options.noise_suppression = false;

    auto source = factory.CreateAudioSource(options);
    auto created = factory.CreateAudioTrack(track, source.get());
    created->set_enabled(!engine_.muted());

    webrtc::RtpTransceiverInit init;
    init.direction = webrtc::RtpTransceiverDirection::kSendOnly;
    init.stream_ids = { track };
    init.send_encodings.emplace_back();
    init.send_encodings.back().max_bitrate_bps = 48000;

    auto added = peer_->AddTransceiver(created, init);

    if (!added.ok()) {
        fail(added.error().message());
        return;
    }

    microphone_ = created;
}

void Connection::add_screen_audio(webrtc::PeerConnectionFactoryInterface& factory, const std::string& track,
    webrtc::scoped_refptr<ScreenAudioSource> source, uint32_t kbps)
{
    stop_screen_audio();
    auto created = factory.CreateAudioTrack(track, source.get());

    webrtc::RtpTransceiverInit init;
    init.direction = webrtc::RtpTransceiverDirection::kSendOnly;
    init.stream_ids = { track };
    init.send_encodings.emplace_back();
    init.send_encodings.back().max_bitrate_bps = static_cast<int>(kbps * 1000);

    auto added = peer_->AddTransceiver(created, init);

    if (!added.ok()) {
        fail(added.error().message());
        return;
    }

    screen_audio_ = added.MoveValue();
    screen_audio_track_ = track;
}

void Connection::set_screen_audio_bitrate(const std::string& track, uint32_t kbps)
{
    if (!screen_audio_ || screen_audio_track_ != track) {
        return;
    }

    const auto sender = screen_audio_->sender();
    webrtc::RtpParameters parameters = sender->GetParameters();

    for (webrtc::RtpEncodingParameters& encoding : parameters.encodings) {
        encoding.max_bitrate_bps = static_cast<int>(kbps * 1000);
    }

    const webrtc::RTCError error = sender->SetParameters(parameters);

    if (!error.ok()) {
        engine_.emit_error(id_, 0, BV_ERROR_INVALID_ARGUMENT, error.message());
    }
}

void Connection::stop_screen_audio()
{
    if (!screen_audio_) {
        return;
    }

    const webrtc::RTCError error = peer_->RemoveTrackOrError(screen_audio_->sender());

    if (!error.ok()) {
        fail(error.message());
    }

    screen_audio_ = nullptr;
    screen_audio_track_.clear();
}

void Connection::remove_track(const std::string& track)
{
    if (screen_audio_ && screen_audio_track_ == track) {
        stop_screen_audio();
        return;
    }

    if (const LocalVideo* video = local_video(track)) {
        stop_sending(*video);
        std::erase_if(local_videos_, [&](const LocalVideo& other) { return other.track->id() == track; });
        return;
    }

    if (!microphone_ || microphone_->id() != track) {
        return;
    }

    for (const auto& transceiver : peer_->GetTransceivers()) {
        if (transceiver->sender()->track() != microphone_) {
            continue;
        }

        const webrtc::RTCError error = peer_->RemoveTrackOrError(transceiver->sender());

        if (!error.ok()) {
            fail(error.message());
            return;
        }
    }

    microphone_ = nullptr;
}

void Connection::add_receivers(uint32_t audio, uint32_t video)
{
    webrtc::RtpTransceiverInit init;
    init.direction = webrtc::RtpTransceiverDirection::kRecvOnly;

    for (uint32_t i = 0; i < audio + video; ++i) {
        auto added = peer_->AddTransceiver(i < audio ? webrtc::MediaType::AUDIO : webrtc::MediaType::VIDEO, init);

        if (!added.ok()) {
            fail(added.error().message());
            return;
        }

        if (i >= audio) {
            add_video_receiver(added.MoveValue());
        }
    }
}

void Connection::create_offer()
{
    auto observer = webrtc::make_ref_counted<CreateObserver>(
        [&engine = engine_, serial = serial_](auto offer, webrtc::RTCError error) {
            engine.post_to(serial, [offer = std::move(offer), error = std::move(error)](Connection& self) mutable {
                if (offer) {
                    self.offer_created(std::move(offer));
                } else {
                    self.fail(error.message());
                }
            });
        });

    peer_->CreateOffer(observer.get(), webrtc::PeerConnectionInterface::RTCOfferAnswerOptions());
}

void Connection::offer_created(std::unique_ptr<webrtc::SessionDescriptionInterface> offer)
{
    prefer_stereo_opus(*offer->description());

    if (!start_chosen_ && !local_videos_.empty()) {
        choose_start_bitrate();
    }

    add_start_bitrate(*offer->description(), webrtc::RtpTransceiverDirection::kSendOnly);
    std::string sdp = offer->ToString();

    auto observer = webrtc::make_ref_counted<LocalObserver>(
        [&engine = engine_, serial = serial_, sdp = std::move(sdp)](webrtc::RTCError error) {
            engine.post_to(serial, [sdp, error = std::move(error)](Connection& self) {
                if (error.ok()) {
                    self.offer_applied(sdp);
                } else {
                    self.fail(error.message());
                }
            });
        });

    peer_->SetLocalDescription(std::move(offer), observer);
}

void Connection::offer_applied(const std::string& sdp)
{
    std::vector<std::pair<std::string, std::string>> sending;

    for (const auto& transceiver : peer_->GetTransceivers()) {
        const auto track = transceiver->sender()->track();
        const auto mid = transceiver->mid();

        if (track && mid) {
            sending.emplace_back(track->id(), *mid);
        }
    }

    std::vector<BvTrackSection> sections;
    sections.reserve(sending.size());

    for (const auto& [track, mid] : sending) {
        sections.push_back({ track.c_str(), mid.c_str() });
    }

    BvEvent event { };
    event.kind = BV_EVENT_OFFER;
    event.connection = id_;
    event.data.offer = { sdp.c_str(), sections.data(), sections.size() };
    engine_.emit(event);
}

void Connection::set_answer(const std::string& sdp)
{
    webrtc::SdpParseError parse_error;
    auto answer = webrtc::CreateSessionDescription(webrtc::SdpType::kAnswer, sdp, &parse_error);

    if (!answer) {
        fail("invalid answer: " + parse_error.description);
        return;
    }

    prefer_stereo_opus(*answer->description());

    if (screen_audio_ && screen_audio_->mid()) {
        forbid_dtx(*answer->description(), *screen_audio_->mid());
    }

    // The sending side reads it from the remote description.
    add_start_bitrate(*answer->description(), webrtc::RtpTransceiverDirection::kRecvOnly);

    std::map<std::string, RemoteTrack> tracks;

    for (const webrtc::ContentInfo& content : answer->description()->contents()) {
        const webrtc::MediaContentDescription* media = content.media_description();
        const bool sends = media->direction() == webrtc::RtpTransceiverDirection::kSendRecv
            || media->direction() == webrtc::RtpTransceiverDirection::kSendOnly;
        const bool audio = media->type() == webrtc::MediaType::AUDIO;

        if (content.rejected || !sends || media->streams().empty()
            || (!audio && media->type() != webrtc::MediaType::VIDEO)) {
            continue;
        }

        const webrtc::StreamParams& stream = media->streams().front();
        tracks[content.mid()] = { stream.id, std::string(stream.first_stream_id()), audio };
    }

    // Before the description applies, so the first frames have their track.
    for (Receiver& receiver : video_receivers_) {
        const auto mid = receiver.transceiver->mid();
        const auto found = mid ? tracks.find(*mid) : tracks.end();
        const std::string track = found == tracks.end() ? std::string() : found->second.track;

        if (receiver.sink->state().track != track) {
            receiver.width = 0;
            receiver.height = 0;
            receiver.sink->set_track(track);
        }
    }

    auto observer = webrtc::make_ref_counted<RemoteObserver>(
        [&engine = engine_, serial = serial_, tracks = std::move(tracks)](webrtc::RTCError error) {
            engine.post_to(serial, [tracks, error = std::move(error)](Connection& self) {
                if (error.ok()) {
                    self.answer_applied(tracks);
                } else {
                    self.fail(error.message());
                }
            });
        });

    peer_->SetRemoteDescription(std::move(answer), observer);
}

void Connection::answer_applied(std::map<std::string, RemoteTrack> tracks)
{
    const auto same = [](const std::map<std::string, RemoteTrack>& map, const std::string& mid,
                          const RemoteTrack& track) {
        const auto found = map.find(mid);

        return found != map.end() && found->second.track == track.track && found->second.stream == track.stream;
    };

    const auto previous = std::exchange(remote_tracks_, std::move(tracks));
    apply_playback();

    for (const auto& [mid, track] : previous) {
        if (!same(remote_tracks_, mid, track)) {
            emit_remote(BV_EVENT_REMOTE_TRACK_REMOVED, track);
        }
    }

    for (const auto& [mid, track] : remote_tracks_) {
        if (!same(previous, mid, track)) {
            emit_remote(BV_EVENT_REMOTE_TRACK_ADDED, track);
        }
    }

    report_video_sizes();
    answered_ = true;

    for (auto& candidate : pending_candidates_) {
        apply_candidate(std::move(candidate));
    }

    pending_candidates_.clear();
}

void Connection::add_candidate(const std::string& mid, int line, const std::string& candidate)
{
    if (candidate.empty()) {
        return;
    }

    webrtc::SdpParseError error;
    std::unique_ptr<webrtc::IceCandidate> parsed { webrtc::CreateIceCandidate(mid, line, candidate, &error) };

    if (!parsed) {
        drop_candidate();
    } else if (!answered_) {
        pending_candidates_.push_back(std::move(parsed));
    } else {
        apply_candidate(std::move(parsed));
    }
}

// A candidate that does not apply is no reason to give the connection up.
void Connection::apply_candidate(std::unique_ptr<webrtc::IceCandidate> candidate)
{
    peer_->AddIceCandidate(std::move(candidate), [](webrtc::RTCError error) {
        if (!error.ok()) {
            drop_candidate();
        }
    });
}

void Connection::set_volume(const std::string& track, float volume)
{
    volumes_[track] = volume;
    apply_playback();
}

void Connection::apply_muted()
{
    if (microphone_) {
        microphone_->set_enabled(!engine_.muted());
    }
}

void Connection::apply_playback()
{
    for (const auto& transceiver : peer_->GetTransceivers()) {
        auto track = transceiver->receiver()->track();

        if (!track || track->kind() != webrtc::MediaStreamTrackInterface::kAudioKind) {
            continue;
        }

        auto* audio = static_cast<webrtc::AudioTrackInterface*>(track.get());
        audio->set_enabled(!engine_.deafened());

        const auto mid = transceiver->mid();
        const auto remote = mid ? remote_tracks_.find(*mid) : remote_tracks_.end();

        if (remote == remote_tracks_.end()) {
            continue;
        }

        const auto found = volumes_.find(remote->second.track);
        const double volume = found == volumes_.end() ? 1.0 : static_cast<double>(found->second);

        engine_.signaling_thread()->BlockingCall([audio, volume] { audio->GetSource()->SetVolume(volume); });
    }
}

void Connection::emit_remote(BvEventKind kind, const RemoteTrack& track)
{
    BvEvent event { };
    event.kind = kind;
    event.connection = id_;
    event.data.remote_track = { track.track.c_str(), track.stream.c_str(), track.audio };
    engine_.emit(event);
}

void Connection::fail(const std::string& message)
{
    engine_.emit_error(id_, 0, BV_ERROR_NEGOTIATION_FAILED, message);
}

void Connection::OnIceCandidate(const webrtc::IceCandidate* candidate)
{
    engine_.post_to(serial_,
        [mid = candidate->sdp_mid(), line = candidate->sdp_mline_index(), sdp = candidate->ToString()](Connection& self) {
            BvEvent event { };
            event.kind = BV_EVENT_CANDIDATE;
            event.connection = self.id_;
            event.data.candidate = { mid.c_str(), line, sdp.c_str() };
            self.engine_.emit(event);
        });
}

void Connection::OnConnectionChange(webrtc::PeerConnectionInterface::PeerConnectionState state)
{
    using State = webrtc::PeerConnectionInterface::PeerConnectionState;

    BvConnectionState reported;

    if (state == State::kConnected) {
        reported = BV_CONNECTION_CONNECTED;
    } else if (state == State::kDisconnected) {
        reported = BV_CONNECTION_INTERRUPTED;
    } else if (state == State::kFailed) {
        reported = BV_CONNECTION_FAILED;
    } else {
        return;
    }

    engine_.post_to(serial_, [reported](Connection& self) {
        BvEvent event { };
        event.kind = BV_EVENT_CONNECTION_STATE;
        event.connection = self.id_;
        event.data.connection_state = reported;
        self.engine_.emit(event);
    });
}

// A track may start playing before the answer is reported as applied.
void Connection::OnTrack(webrtc::scoped_refptr<webrtc::RtpTransceiverInterface> transceiver)
{
    auto track = transceiver->receiver()->track();

    if (engine_.deafened() && track) {
        track->set_enabled(false);
    }
}

} // namespace binguschat::voice
