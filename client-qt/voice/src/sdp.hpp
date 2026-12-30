// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "api/jsep.h"
#include "api/set_local_description_observer_interface.h"
#include "api/set_remote_description_observer_interface.h"
#include "media/base/codec.h"
#include "pc/session_description.h"

#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace binguschat::voice {

class CreateObserver : public webrtc::CreateSessionDescriptionObserver {
public:
    // The description is null on failure.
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

// For setting either description.
class ApplyObserver : public webrtc::SetLocalDescriptionObserverInterface,
                      public webrtc::SetRemoteDescriptionObserverInterface {
public:
    using Done = std::function<void(webrtc::RTCError)>;

    explicit ApplyObserver(Done done)
        : done_(std::move(done))
    {
    }

    void OnSetLocalDescriptionComplete(webrtc::RTCError error) override { done_(std::move(error)); }
    void OnSetRemoteDescriptionComplete(webrtc::RTCError error) override { done_(std::move(error)); }

private:
    Done done_;
};

template <typename Change>
void change_codecs(webrtc::MediaContentDescription& media, Change&& change)
{
    std::vector<webrtc::Codec> codecs = media.codecs();

    for (webrtc::Codec& codec : codecs) {
        change(codec);
    }

    media.set_codecs(codecs);
}

} // namespace binguschat::voice
