// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "microphone_check.hpp"

#include "engine.hpp"

#include "api/audio_options.h"
#include "api/jsep.h"
#include "api/make_ref_counted.h"
#include "api/set_local_description_observer_interface.h"
#include "api/set_remote_description_observer_interface.h"
#include "api/units/time_delta.h"
#include "rtc_base/event.h"

#include <string>
#include <utility>

namespace binguschat::voice {

namespace {

    constexpr webrtc::TimeDelta level_interval = webrtc::TimeDelta::Millis(50);
    constexpr webrtc::TimeDelta step_timeout = webrtc::TimeDelta::Seconds(5);

    // What one asynchronous step leaves behind, held by both sides in case the wait gives up.
    struct Step {
        webrtc::Event done;
        bool ok = false;
        std::unique_ptr<webrtc::SessionDescriptionInterface> description;

        bool wait() { return done.Wait(step_timeout) && ok; }
    };

    class Created : public webrtc::CreateSessionDescriptionObserver {
    public:
        explicit Created(std::shared_ptr<Step> step)
            : step_(std::move(step))
        {
        }

        void OnSuccess(webrtc::SessionDescriptionInterface* description) override
        {
            step_->description.reset(description);
            step_->ok = true;
            step_->done.Set();
        }

        void OnFailure(webrtc::RTCError) override { step_->done.Set(); }

    private:
        std::shared_ptr<Step> step_;
    };

    class Applied : public webrtc::SetLocalDescriptionObserverInterface,
                    public webrtc::SetRemoteDescriptionObserverInterface {
    public:
        explicit Applied(std::shared_ptr<Step> step)
            : step_(std::move(step))
        {
        }

        void OnSetLocalDescriptionComplete(webrtc::RTCError error) override { finish(error); }
        void OnSetRemoteDescriptionComplete(webrtc::RTCError error) override { finish(error); }

    private:
        void finish(const webrtc::RTCError& error)
        {
            step_->ok = error.ok();
            step_->done.Set();
        }

        std::shared_ptr<Step> step_;
    };

    std::unique_ptr<webrtc::SessionDescriptionInterface> create(webrtc::PeerConnectionInterface& peer, bool offer)
    {
        auto step = std::make_shared<Step>();
        auto observer = webrtc::make_ref_counted<Created>(step);

        if (offer) {
            peer.CreateOffer(observer.get(), webrtc::PeerConnectionInterface::RTCOfferAnswerOptions());
        } else {
            peer.CreateAnswer(observer.get(), webrtc::PeerConnectionInterface::RTCOfferAnswerOptions());
        }

        return step->wait() ? std::move(step->description) : nullptr;
    }

    bool apply_local(
        webrtc::PeerConnectionInterface& peer, std::unique_ptr<webrtc::SessionDescriptionInterface> description)
    {
        auto step = std::make_shared<Step>();
        peer.SetLocalDescription(std::move(description), webrtc::make_ref_counted<Applied>(step));

        return step->wait();
    }

    bool apply_remote(
        webrtc::PeerConnectionInterface& peer, std::unique_ptr<webrtc::SessionDescriptionInterface> description)
    {
        auto step = std::make_shared<Step>();
        peer.SetRemoteDescription(std::move(description), webrtc::make_ref_counted<Applied>(step));

        return step->wait();
    }

} // namespace

// libwebrtc processes the microphone only while something sends it, so it is sent between two peer
// connections in this process.
class MicrophoneCheck::Peer : public webrtc::PeerConnectionObserver {
public:
    explicit Peer(bool play)
        : play_(play)
    {
    }

    ~Peer() override
    {
        if (connection) {
            connection->Close();
        }
    }

    bool open(webrtc::PeerConnectionFactoryInterface& factory)
    {
        webrtc::PeerConnectionInterface::RTCConfiguration configuration;
        configuration.sdp_semantics = webrtc::SdpSemantics::kUnifiedPlan;

        auto created
            = factory.CreatePeerConnectionOrError(configuration, webrtc::PeerConnectionDependencies(this));

        if (!created.ok()) {
            return false;
        }

        connection = created.MoveValue();

        return true;
    }

    void OnSignalingChange(webrtc::PeerConnectionInterface::SignalingState) override { }
    void OnDataChannel(webrtc::scoped_refptr<webrtc::DataChannelInterface>) override { }
    void OnIceCandidate(const webrtc::IceCandidate*) override { }

    void OnIceGatheringChange(webrtc::PeerConnectionInterface::IceGatheringState state) override
    {
        if (state == webrtc::PeerConnectionInterface::kIceGatheringComplete) {
            gathered.Set();
        }
    }

    void OnTrack(webrtc::scoped_refptr<webrtc::RtpTransceiverInterface> transceiver) override
    {
        if (!play_) {
            transceiver->receiver()->track()->set_enabled(false);
        }
    }

    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> connection;
    webrtc::Event gathered;

private:
    const bool play_;
};

std::unique_ptr<MicrophoneCheck> MicrophoneCheck::start(Engine& engine,
    webrtc::PeerConnectionFactoryInterface& factory, webrtc::scoped_refptr<webrtc::AudioProcessing> processing,
    std::shared_ptr<CaptureLevel> level, bool listen)
{
    std::unique_ptr<MicrophoneCheck> check { new MicrophoneCheck(std::move(processing), listen) };

    if (!check->connect(factory)) {
        return nullptr;
    }

    level->take();
    check->report_ = webrtc::RepeatingTaskHandle::DelayedStart(
        webrtc::TaskQueueBase::Current(), level_interval,
        [&engine, level = std::move(level), processing = check->processing_] {
            // A muted call says nobody uses the output, and the microphone then reads as silent.
            processing->set_output_will_be_muted(false);

            const CaptureLevel::Reading reading = level->take();

            BvEvent event { };
            event.kind = BV_EVENT_MICROPHONE_LEVEL;
            event.data.microphone_level = { reading.peak_db, reading.open };
            engine.emit(event);

            return level_interval;
        });

    return check;
}

MicrophoneCheck::MicrophoneCheck(webrtc::scoped_refptr<webrtc::AudioProcessing> processing, bool listen)
    : processing_(std::move(processing))
    , listen_(listen)
{
}

MicrophoneCheck::~MicrophoneCheck()
{
    report_.Stop();
    sender_.reset();
    receiver_.reset();

    if (listen_) {
        webrtc::AudioProcessing::Config config = processing_->GetConfig();
        config.echo_canceller.enabled = true;
        processing_->ApplyConfig(config);
    }
}

bool MicrophoneCheck::connect(webrtc::PeerConnectionFactoryInterface& factory)
{
    sender_ = std::make_unique<Peer>(false);
    receiver_ = std::make_unique<Peer>(listen_);

    // These two also use the loopback interface, so that the check needs no network.
    webrtc::PeerConnectionFactoryInterface::Options options;
    options.network_ignore_mask = 0;
    factory.SetOptions(options);
    const bool opened = sender_->open(factory) && receiver_->open(factory);
    factory.SetOptions(webrtc::PeerConnectionFactoryInterface::Options());

    if (!opened) {
        return false;
    }

    // Echo cancellation would take the played back microphone for echo.
    webrtc::AudioOptions audio;
    audio.echo_cancellation = !listen_;
    audio.auto_gain_control = true;
    audio.noise_suppression = false;

    auto source = factory.CreateAudioSource(audio);
    auto track = factory.CreateAudioTrack("microphone-check", source.get());

    webrtc::RtpTransceiverInit init;
    init.direction = webrtc::RtpTransceiverDirection::kSendOnly;
    init.send_encodings.emplace_back();
    init.send_encodings.back().max_bitrate_bps = 48000;

    webrtc::PeerConnectionInterface& sender = *sender_->connection;
    webrtc::PeerConnectionInterface& receiver = *receiver_->connection;

    if (!sender.AddTransceiver(track, init).ok()) {
        return false;
    }

    // The offer carries the sender's candidates; the receiver's are learned from its checks.
    if (!apply_local(sender, create(sender, true)) || !sender_->gathered.Wait(step_timeout)) {
        return false;
    }

    std::string offer;
    sender.local_description()->ToString(&offer);

    if (!apply_remote(receiver, webrtc::CreateSessionDescription(webrtc::SdpType::kOffer, offer))) {
        return false;
    }

    auto answer = create(receiver, false);

    if (!answer) {
        return false;
    }

    std::string sdp;
    answer->ToString(&sdp);

    return apply_local(receiver, std::move(answer))
        && apply_remote(sender, webrtc::CreateSessionDescription(webrtc::SdpType::kAnswer, sdp));
}

} // namespace binguschat::voice
