// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "voice_store.hpp"

#include "camera_capture.hpp"
#include "screen_capture.hpp"
#include "video_feeds.hpp"

#include <QTimer>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace binguschat::ui {

namespace {

    const QString SUPPRESSION_SETTING = QStringLiteral("voice.noise_suppression");
    const QString AUTOMATIC_SETTING = QStringLiteral("voice.automatic_sensitivity");
    const QString SENSITIVITY_SETTING = QStringLiteral("voice.sensitivity_db");
    const QString HARDWARE_ENCODING_SETTING = QStringLiteral("video.hardware_encoding");

    constexpr std::chrono::milliseconds SAVE_DELAY { 500 };

    // False when it was already so.
    bool set_member(QSet<QString>& members, const QString& member_id, bool in)
    {
        if (in == members.contains(member_id)) {
            return false;
        }

        if (in) {
            members.insert(member_id);
        } else {
            members.remove(member_id);
        }

        return true;
    }

    QString suppression_name(core::NoiseSuppression suppression)
    {
        switch (suppression) {
        case core::NoiseSuppression::OFF:
            return QStringLiteral("off");
        case core::NoiseSuppression::LOW:
            return QStringLiteral("low");
        case core::NoiseSuppression::HIGH:
            break;
        }

        return QStringLiteral("high");
    }

} // namespace

VoiceStore::VoiceStore(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , capture_ { new CameraCapture { bridge.camera_input(), this } }
    , screen_capture_ { new ScreenCapture { bridge.screen_input(), this } }
    , feeds_ { new VideoFeeds { bridge, this } }
    , save_timer_ { new QTimer { this } }
{
    connect(&bridge_, &Bridge::voice_connection_changed, this, &VoiceStore::connection_changed);
    connect(&bridge_, &Bridge::voice_failed, this, &VoiceStore::failed);
    connect(&bridge_, &Bridge::shareable_apps_changed, this, &VoiceStore::shareable_apps_changed);
    connect(&bridge_, &Bridge::microphone_level, this, &VoiceStore::microphone_level);
    connect(&bridge_, &Bridge::settings_restored, this, &VoiceStore::restore_processing);
    connect(&bridge_, &Bridge::settings_restored, this, &VoiceStore::restore_hardware_encoding);
    connect(&bridge_, &Bridge::member_volumes_restored, this, [this](const QHash<QString, int>& volumes) { member_volumes_ = volumes; });

    save_timer_->setSingleShot(true);
    save_timer_->setInterval(SAVE_DELAY);
    connect(save_timer_, &QTimer::timeout, this, &VoiceStore::save_processing);

    connect(&bridge_, &Bridge::local_video_changed, this, &VoiceStore::video_state_changed);

    connect(&bridge_, &Bridge::video_tracks_changed, this, [this](const QString&, const QString&, const QList<VideoTrackInfo>& tracks) {
        video_tracks_ = tracks;

        // A share that ended is not watched when the member shares again; a reconnect announces
        // the tracks again, so it keeps them.
        qsizetype watched = watched_screens_.size();

        if (phase_ != Phase::RECONNECTING) {
            watched_screens_.removeIf([this](const QString& id) { return video_track(id, core::VideoSource::SCREEN) == nullptr; });
        }

        emit video_tracks_changed();

        if (watched_screens_.size() != watched) {
            emit watched_screens_changed();
        }
    });

    connect(capture_, &CameraCapture::failed, this, [this](const QString& message) {
        stop_video(core::VideoSource::CAMERA);
        emit notice(message);
    });

    connect(screen_capture_, &ScreenCapture::failed, this, [this](const QString& message) {
        stop_video(core::VideoSource::SCREEN);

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
    // Unmuting while deafened undeafens too.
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

    if (check_ == core::MicrophoneCheck::LISTEN) {
        check_microphone(core::MicrophoneCheck::METER);
    }

    bridge_.join_voice(origin, channel_id);
}

void VoiceStore::leave()
{
    bridge_.leave_voice();
}

const VoiceStore::Processing& VoiceStore::processing() const noexcept
{
    return processing_;
}

void VoiceStore::set_processing(const Processing& processing)
{
    processing_ = processing;
    bridge_.set_voice_processing(processing.noise_suppression, processing.automatic_sensitivity, processing.sensitivity_db);

    // Saved once a dragged slider rests.
    save_timer_->start();

    emit processing_changed();
}

void VoiceStore::save_processing()
{
    bridge_.save_setting(SUPPRESSION_SETTING, suppression_name(processing_.noise_suppression));
    bridge_.save_setting(AUTOMATIC_SETTING, processing_.automatic_sensitivity ? QStringLiteral("on") : QStringLiteral("off"));
    bridge_.save_setting(SENSITIVITY_SETTING, QString::number(static_cast<double>(processing_.sensitivity_db), 'f', 1));
}

// Sent even when nothing was saved, so the core has the defaults too.
void VoiceStore::restore_processing(const QHash<QString, QString>& settings)
{
    QString suppression = settings.value(SUPPRESSION_SETTING);

    if (suppression == QStringLiteral("off")) {
        processing_.noise_suppression = core::NoiseSuppression::OFF;
    } else if (suppression == QStringLiteral("low")) {
        processing_.noise_suppression = core::NoiseSuppression::LOW;
    } else {
        processing_.noise_suppression = core::NoiseSuppression::HIGH;
    }

    processing_.automatic_sensitivity = settings.value(AUTOMATIC_SETTING) != QStringLiteral("off");

    bool valid = false;
    float sensitivity = settings.value(SENSITIVITY_SETTING).toFloat(&valid);

    if (valid && std::isfinite(sensitivity)) {
        processing_.sensitivity_db = std::clamp(sensitivity, -100.0F, 0.0F);
    }

    bridge_.set_voice_processing(processing_.noise_suppression, processing_.automatic_sensitivity, processing_.sensitivity_db);
    emit processing_changed();
}

bool VoiceStore::hardware_encoding() const noexcept
{
    return hardware_encoding_;
}

void VoiceStore::set_hardware_encoding(bool enabled)
{
    if (enabled == hardware_encoding_) {
        return;
    }

    hardware_encoding_ = enabled;
    bridge_.set_hardware_encoding(enabled);
    bridge_.save_setting(HARDWARE_ENCODING_SETTING, enabled ? QStringLiteral("on") : QStringLiteral("off"));
    emit hardware_encoding_changed();
}

void VoiceStore::restore_hardware_encoding(const QHash<QString, QString>& settings)
{
    hardware_encoding_ = settings.value(HARDWARE_ENCODING_SETTING) != QStringLiteral("off");
    bridge_.set_hardware_encoding(hardware_encoding_);
    emit hardware_encoding_changed();
}

core::MicrophoneCheck VoiceStore::microphone_check() const noexcept
{
    return check_;
}

void VoiceStore::check_microphone(core::MicrophoneCheck mode)
{
    if (mode == check_) {
        return;
    }

    check_ = mode;
    check_request_ = bridge_.check_microphone(mode);

    if (mode == core::MicrophoneCheck::OFF) {
        check_request_ = 0;
    }

    emit microphone_check_changed();
}

// A change still waiting to be saved is saved now.
VoiceStore::~VoiceStore()
{
    if (save_timer_->isActive()) {
        save_processing();
    }
}

VoiceStore::OwnVideo& VoiceStore::own(core::VideoSource source) noexcept
{
    return source == core::VideoSource::CAMERA ? camera_ : screen_;
}

void VoiceStore::stop_capture(core::VideoSource source)
{
    if (source == core::VideoSource::CAMERA) {
        capture_->stop();
    } else {
        screen_capture_->stop();
    }
}

core::LocalVideoState VoiceStore::shown_state(const OwnVideo& video) const noexcept
{
    // Off as soon as the user turns it off, without waiting for the call to agree.
    if (!video.wanted) {
        return core::LocalVideoState::OFF;
    }

    return video.state == core::LocalVideoState::OFF ? core::LocalVideoState::STARTING : video.state;
}

void VoiceStore::emit_changed(core::VideoSource source)
{
    if (source == core::VideoSource::CAMERA) {
        emit camera_changed();
    } else {
        emit screen_changed();
    }
}

void VoiceStore::video_state_changed(core::VideoSource source, core::LocalVideoState state)
{
    OwnVideo& video = own(source);

    if (state == video.state) {
        return;
    }

    video.state = state;

    // The call ended, or the video could not be published.
    if (state == core::LocalVideoState::OFF && video.wanted) {
        video.wanted = false;
        stop_capture(source);
    }

    emit_changed(source);
}

void VoiceStore::stop_video(core::VideoSource source)
{
    // The screen is captured for its preview before it is shared.
    stop_capture(source);

    OwnVideo& video = own(source);

    if (!video.wanted) {
        return;
    }

    video.wanted = false;
    bridge_.set_video(source);
    emit_changed(source);
}

core::LocalVideoState VoiceStore::camera() const noexcept
{
    return shown_state(camera_);
}

void VoiceStore::toggle_camera()
{
    if (camera_.wanted) {
        stop_video(core::VideoSource::CAMERA);
        return;
    }

    if (!in_call()) {
        return;
    }

    camera_.wanted = true;
    camera_.request = bridge_.set_video(core::VideoSource::CAMERA, core::VideoOptions { .width = 1280, .height = 720, .fps = 30 });
    capture_->start();
    emit camera_changed();
}

CameraCapture& VoiceStore::capture() const noexcept
{
    return *capture_;
}

core::LocalVideoState VoiceStore::screen() const noexcept
{
    return shown_state(screen_);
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

    screen_.wanted = true;
    screen_options_ = options;

    std::optional<core::ScreenAudio> audio;

    if (options.audio) {
        audio = core::ScreenAudio { .all_apps = options.all_apps, .apps = { }, .kbps = options.audio_kbps };

        for (const QString& app : options.apps) {
            audio->apps.push_back(app.toStdString());
        }
    }

    core::VideoOptions video { .height = options.max_height, .fps = options.fps, .kbps = options.kbps, .motion = options.motion };

    screen_.request = bridge_.set_video(core::VideoSource::SCREEN, video, std::move(audio));
    screen_capture_->set_live(true);
    emit screen_changed();
}

std::optional<VoiceStore::ScreenOptions> VoiceStore::screen_options() const
{
    return screen_.wanted ? std::optional { screen_options_ } : std::nullopt;
}

void VoiceStore::stop_screen()
{
    stop_video(core::VideoSource::SCREEN);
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

bool VoiceStore::watching_screen(const QString& member_id) const
{
    return watched_screens_.contains(member_id);
}

void VoiceStore::set_watching_screen(const QString& member_id, bool watching)
{
    if (set_member(watched_screens_, member_id, watching)) {
        emit watched_screens_changed();
    }
}

bool VoiceStore::screen_in_window(const QString& member_id) const
{
    return windowed_screens_.contains(member_id);
}

void VoiceStore::set_screen_in_window(const QString& member_id, bool in_window)
{
    if (set_member(windowed_screens_, member_id, in_window)) {
        emit watched_screens_changed();
    }
}

VoiceStore::ScreenSound VoiceStore::screen_sound(const QString& member_id) const
{
    return screen_sounds_.value(member_id);
}

void VoiceStore::set_screen_sound(const QString& member_id, ScreenSound sound)
{
    sound.volume = std::clamp(sound.volume, 0.0F, core::MAX_SCREEN_VOLUME);
    ScreenSound& current = screen_sounds_[member_id];

    if (std::abs(current.volume - sound.volume) < 0.001F && current.muted == sound.muted) {
        return;
    }

    current = sound;
    bridge_.set_screen_volume(member_id, sound.muted ? 0.0F : sound.volume);
    emit screen_sound_changed(member_id);
}

void VoiceStore::toggle_screen_sound(const QString& member_id)
{
    ScreenSound sound = screen_sound(member_id);
    sound.muted = !sound.muted;

    // Unmuting at no volume would still be silent.
    if (!sound.muted && sound.volume < 0.005F) {
        sound.volume = 1;
    }

    set_screen_sound(member_id, sound);
}

int VoiceStore::member_volume(const QString& issuer, const QString& subject) const
{
    return member_volumes_.value(Bridge::member_volume_key(issuer, subject), core::DEFAULT_MEMBER_VOLUME);
}

void VoiceStore::set_member_volume(const QString& issuer, const QString& subject, int percent)
{
    percent = std::clamp(percent, 0, core::MAX_MEMBER_VOLUME);

    if (percent == member_volume(issuer, subject)) {
        return;
    }

    QString key = Bridge::member_volume_key(issuer, subject);

    if (percent == core::DEFAULT_MEMBER_VOLUME) {
        member_volumes_.remove(key);
    } else {
        member_volumes_.insert(key, percent);
    }

    bridge_.set_member_volume(issuer, subject, percent);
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
        for (auto source : { core::VideoSource::CAMERA, core::VideoSource::SCREEN }) {
            own(source).wanted = false;
            stop_capture(source);
        }

        call_origin_.clear();
        call_channel_.clear();

        if (!watched_screens_.isEmpty()) {
            watched_screens_.clear();
            emit watched_screens_changed();
        }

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

    if (request != 0 && request == check_request_) {
        check_ = core::MicrophoneCheck::OFF;
        check_request_ = 0;
        emit microphone_check_changed();
        emit microphone_check_failed(code == QStringLiteral("in_call") ? tr("You cannot hear yourself during a call.") : tr("The microphone could not be checked."));
        return;
    }

    if (request != 0 && request == camera_.request) {
        stop_video(core::VideoSource::CAMERA);
        emit notice(code == QStringLiteral("missing_permission") ? tr("You cannot use your camera in this channel.") : tr("Your camera could not be shared."));
        return;
    }

    if (request != 0 && request == screen_.request) {
        if (code == QStringLiteral("screen_audio_failed")) {
            screen_options_.audio = false;
            emit notice(tr("Your screen is shared without sound: the applications could not be heard."));
            return;
        }

        stop_video(core::VideoSource::SCREEN);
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
