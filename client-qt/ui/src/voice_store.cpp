// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "voice_store.hpp"

#include "camera_capture.hpp"
#include "screen_capture.hpp"
#include "video_feeds.hpp"

#include <algorithm>

namespace binguschat::ui {

VoiceStore::VoiceStore(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , capture_ { new CameraCapture { bridge.camera_input(), this } }
    , screen_capture_ { new ScreenCapture { bridge.screen_input(), this } }
    , feeds_ { new VideoFeeds { bridge, this } }
{
    connect(&bridge_, &Bridge::voice_connection_changed, this, &VoiceStore::connection_changed);
    connect(&bridge_, &Bridge::voice_failed, this, &VoiceStore::failed);
    connect(&bridge_, &Bridge::shareable_apps_changed, this, &VoiceStore::shareable_apps_changed);

    connect(&bridge_, &Bridge::local_video_changed, this, [this](core::VideoSource source, core::LocalVideoState state) {
        if (source == core::VideoSource::SCREEN) {
            if (state == screen_) {
                return;
            }

            screen_ = state;

            if (state == core::LocalVideoState::OFF && screen_wanted_) {
                screen_wanted_ = false;
                screen_capture_->stop();
            }

            emit screen_changed();
            return;
        }

        if (state == camera_) {
            return;
        }

        camera_ = state;

        // The call ended, or the camera could not be published.
        if (state == core::LocalVideoState::OFF && camera_wanted_) {
            camera_wanted_ = false;
            capture_->stop();
        }

        emit camera_changed();
    });

    connect(&bridge_, &Bridge::video_tracks_changed, this, [this](const QString&, const QString&, const QList<VideoTrackInfo>& tracks) {
        video_tracks_ = tracks;
        emit video_tracks_changed();
    });

    connect(capture_, &CameraCapture::failed, this, [this](const QString& message) {
        stop_camera();
        emit notice(message);
    });

    connect(screen_capture_, &ScreenCapture::failed, this, [this](const QString& message) {
        stop_screen();

        if (!message.isEmpty()) {
            emit notice(message);
        }
    });

    connect(&bridge_, &Bridge::voice_states_changed, this, [this](const QString& origin, const QList<VoiceMemberState>& states) {
        if (states.isEmpty()) {
            states_.remove(origin);
        } else {
            states_.insert(origin, states);
        }

        emit states_changed(origin);
    });

    connect(&bridge_, &Bridge::voice_speakers_changed, this, [this](const QStringList& ids) {
        speakers_ = QSet<QString> { ids.begin(), ids.end() };
        emit speakers_changed();
    });

    connect(&bridge_, &Bridge::voice_level_changed, this, [this](float level) {
        level_ = level;
        emit level_changed(level);
    });

    // A new account starts with no call and no states.
    connect(&bridge_, &Bridge::signed_out, this, [this] {
        QStringList origins = states_.keys();
        states_.clear();

        for (const QString& origin : origins) {
            emit states_changed(origin);
        }
    });
}

VoiceStore::Phase VoiceStore::phase() const noexcept
{
    return phase_;
}

bool VoiceStore::in_call() const noexcept
{
    return phase_ != Phase::IDLE;
}

const QString& VoiceStore::call_origin() const noexcept
{
    return call_origin_;
}

const QString& VoiceStore::call_channel() const noexcept
{
    return call_channel_;
}

bool VoiceStore::in_channel(const QString& origin, const QString& channel_id) const
{
    return in_call() && call_origin_ == origin && call_channel_ == channel_id;
}

const QList<VoiceMemberState>& VoiceStore::states(const QString& origin) const
{
    static const QList<VoiceMemberState> none;
    auto found = states_.constFind(origin);
    return found == states_.constEnd() ? none : *found;
}

bool VoiceStore::speaking(const QString& member_id) const
{
    return in_call() && speakers_.contains(member_id);
}

bool VoiceStore::muted() const noexcept
{
    return muted_;
}

bool VoiceStore::deafened() const noexcept
{
    return deafened_;
}

void VoiceStore::toggle_muted()
{
    // Like Discord: unmuting while deafened hears again too.
    if (deafened_) {
        deafened_ = false;
        muted_ = false;
        bridge_.set_voice_muted(false);
        bridge_.set_voice_deafened(false);
    } else {
        muted_ = !muted_;
        bridge_.set_voice_muted(muted_);
    }

    emit call_changed();
}

void VoiceStore::toggle_deafened()
{
    deafened_ = !deafened_;
    bridge_.set_voice_deafened(deafened_);
    emit call_changed();
}

void VoiceStore::join(const QString& origin, const QString& channel_id)
{
    if (in_channel(origin, channel_id)) {
        return;
    }

    bridge_.join_voice(origin, channel_id);
}

void VoiceStore::leave()
{
    bridge_.leave_voice();
}

float VoiceStore::level() const noexcept
{
    return level_;
}

VoiceStore::~VoiceStore() = default;

core::LocalVideoState VoiceStore::camera() const noexcept
{
    // Off as soon as the user turns it off, without waiting for the call to agree.
    if (!camera_wanted_) {
        return core::LocalVideoState::OFF;
    }

    return camera_ == core::LocalVideoState::OFF ? core::LocalVideoState::STARTING : camera_;
}

void VoiceStore::toggle_camera()
{
    if (camera_wanted_) {
        stop_camera();
        return;
    }

    if (!in_call()) {
        return;
    }

    camera_wanted_ = true;
    camera_request_ = bridge_.set_camera(true);
    capture_->start();
    emit camera_changed();
}

void VoiceStore::stop_camera()
{
    if (!camera_wanted_) {
        return;
    }

    camera_wanted_ = false;
    capture_->stop();
    bridge_.set_camera(false);
    emit camera_changed();
}

CameraCapture& VoiceStore::capture() const noexcept
{
    return *capture_;
}

core::LocalVideoState VoiceStore::screen() const noexcept
{
    if (!screen_wanted_) {
        return core::LocalVideoState::OFF;
    }

    return screen_ == core::LocalVideoState::OFF ? core::LocalVideoState::STARTING : screen_;
}

ScreenCapture& VoiceStore::screen_capture() const noexcept
{
    return *screen_capture_;
}

void VoiceStore::go_live(const ScreenOptions& options)
{
    if (!in_call() || !screen_capture_->active()) {
        return;
    }

    screen_wanted_ = true;
    core::SetScreen screen {
        .request = { },
        .enabled = true,
        .max_height = options.max_height,
        .fps = options.fps,
        .kbps = options.kbps,
        .motion = options.motion,
        .audio = options.audio,
        .all_apps = options.all_apps,
        .apps = { },
        .audio_kbps = options.audio_kbps,
    };

    for (const QString& app : options.apps) {
        screen.apps.push_back(app.toStdString());
    }

    screen_request_ = bridge_.set_screen(std::move(screen));
    screen_capture_->set_live(true);
    emit screen_changed();
}

void VoiceStore::stop_screen()
{
    screen_capture_->stop();

    if (!screen_wanted_) {
        return;
    }

    screen_wanted_ = false;
    bridge_.set_screen();
    emit screen_changed();
}

void VoiceStore::watch_shareable_apps(bool watching)
{
    bridge_.watch_shareable_apps(watching);
}

const QList<VideoTrackInfo>& VoiceStore::video_tracks() const noexcept
{
    return video_tracks_;
}

const VideoTrackInfo* VoiceStore::video_track(const QString& member_id, core::VideoSource source) const
{
    auto found = std::ranges::find_if(video_tracks_, [&](const VideoTrackInfo& track) { return track.member_id == member_id && track.source == source; });
    return found == video_tracks_.end() ? nullptr : &*found;
}

VideoFeeds& VoiceStore::feeds() const noexcept
{
    return *feeds_;
}

void VoiceStore::connection_changed(const QString& origin, const QString& channel_id, core::VoiceConnection state, const QString& reason)
{
    switch (state) {
    case core::VoiceConnection::CONNECTING:
        phase_ = Phase::CONNECTING;
        break;
    case core::VoiceConnection::CONNECTED:
        phase_ = Phase::CONNECTED;
        break;
    case core::VoiceConnection::RECONNECTING:
        phase_ = Phase::RECONNECTING;
        break;
    case core::VoiceConnection::DISCONNECTED:
        phase_ = Phase::IDLE;
        break;
    }

    if (phase_ == Phase::IDLE) {
        if (camera_wanted_) {
            camera_wanted_ = false;
            capture_->stop();
        }

        screen_wanted_ = false;
        screen_capture_->stop();

        call_origin_.clear();
        call_channel_.clear();
        level_ = 0;

        if (!speakers_.isEmpty()) {
            speakers_.clear();
            emit speakers_changed();
        }

        if (reason == QStringLiteral("participant_removed")) {
            emit notice(tr("You were disconnected from voice."));
        } else if (reason == QStringLiteral("duplicate_identity")) {
            emit notice(tr("You joined voice from another device."));
        } else if (reason == QStringLiteral("connection_lost")) {
            emit notice(tr("The voice connection was lost."));
        }
    } else {
        call_origin_ = origin;
        call_channel_ = channel_id;
    }

    emit call_changed();
}

void VoiceStore::failed(quint64 request, const QString& code, const QString& message)
{
    // A join the user replaced or left says nothing.
    if (code == QStringLiteral("cancelled")) {
        return;
    }

    if (request != 0 && request == camera_request_) {
        stop_camera();
        emit notice(code == QStringLiteral("missing_permission") ? tr("You cannot use your camera in this channel.") : tr("Your camera could not be shared."));
        return;
    }

    if (request != 0 && request == screen_request_ && code == QStringLiteral("screen_audio_failed")) {
        emit notice(tr("Your screen is shared without sound: the applications could not be heard."));
        return;
    }

    if (request != 0 && request == screen_request_) {
        stop_screen();
        emit notice(code == QStringLiteral("missing_permission") ? tr("You cannot share your screen in this channel.") : tr("Your screen could not be shared."));
        return;
    }

    if (code == QStringLiteral("voice_unavailable")) {
        emit notice(tr("This guild does not offer voice."));
    } else if (code == QStringLiteral("voice_channel_full")) {
        emit notice(tr("That voice channel is full."));
    } else if (code == QStringLiteral("missing_permission")) {
        emit notice(tr("You cannot join that channel."));
    } else if (code == QStringLiteral("voice_unsupported")) {
        emit notice(tr("Voice is not available in this build."));
    } else if (code == QStringLiteral("device_not_found")) {
        emit notice(tr("That audio device was not found."));
    } else {
        emit notice(message.isEmpty() ? tr("Voice failed.") : message);
    }
}

} // namespace binguschat::ui
