// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

class QTimer;

namespace binguschat::ui {

class CameraCapture;
class ScreenCapture;
class VideoFeeds;

class VoiceStore : public QObject {
    Q_OBJECT

public:
    enum class Phase {
        IDLE,
        CONNECTING,
        CONNECTED,
        RECONNECTING,
    };

    explicit VoiceStore(Bridge& bridge, QObject* parent = nullptr);
    ~VoiceStore() override;

    VoiceStore(const VoiceStore&) = delete;
    VoiceStore& operator=(const VoiceStore&) = delete;
    VoiceStore(VoiceStore&&) = delete;
    VoiceStore& operator=(VoiceStore&&) = delete;

    [[nodiscard]] Phase phase() const noexcept;
    [[nodiscard]] bool in_call() const noexcept;

    // The call's guild and channel; empty while idle.
    [[nodiscard]] const QString& call_origin() const noexcept;
    [[nodiscard]] const QString& call_channel() const noexcept;

    // Whether the user is in this channel's call, or joining it.
    [[nodiscard]] bool in_channel(const QString& origin, const QString& channel_id) const;

    // The members of a guild's voice channels; empty for guilds that are not active.
    [[nodiscard]] const QList<VoiceMemberState>& states(const QString& origin) const;

    // Speaking now; only known while the user is in the call.
    [[nodiscard]] bool speaking(const QString& member_id) const;

    // Muting and deafening stay as the user set them between calls. Deafening mutes too.
    [[nodiscard]] bool muted() const noexcept;
    [[nodiscard]] bool deafened() const noexcept;
    void toggle_muted();
    void toggle_deafened();

    void join(const QString& origin, const QString& channel_id);
    void leave();

    // The user's camera in the call. Capture starts as soon as the user turns it on; the call sends it
    // once the camera is LIVE.
    [[nodiscard]] core::LocalVideoState camera() const noexcept;
    void toggle_camera();
    [[nodiscard]] CameraCapture& capture() const noexcept;

    // How the screen is sent; see core::VideoOptions and core::ScreenAudio.
    struct ScreenOptions {
        std::uint32_t max_height = 1080;
        std::uint32_t fps = 30;
        std::uint32_t kbps = 5000;
        bool motion = false;
        bool audio = false;
        bool all_apps = false;
        QStringList apps;
        std::uint32_t audio_kbps = 128;
    };

    // The user's screen in the call. The capture runs first for the preview; going live sends it.
    [[nodiscard]] core::LocalVideoState screen() const noexcept;
    [[nodiscard]] ScreenCapture& screen_capture() const noexcept;
    void go_live(const ScreenOptions& options);

    // How the screen is sent now, while it is shared. Going live again changes it without stopping.
    [[nodiscard]] std::optional<ScreenOptions> screen_options() const;
    void stop_screen();

    // While watching, shareable_apps_changed lists the applications whose sound can go with the screen.
    void watch_shareable_apps(bool watching);

    // How the microphone is cleaned up before it is sent, kept in the settings; see
    // core::SetVoiceProcessing.
    struct Processing {
        core::NoiseSuppression noise_suppression = core::NoiseSuppression::HIGH;
        bool automatic_sensitivity = true;
        float sensitivity_db = -50;
    };

    [[nodiscard]] const Processing& processing() const noexcept;
    void set_processing(const Processing& processing);

    // Whether the shared screen may be encoded on the GPU, kept in the settings.
    [[nodiscard]] bool hardware_encoding() const noexcept;
    void set_hardware_encoding(bool enabled);

    // Checking the microphone opens it, in a call or not, and sends microphone_level. Listening is not
    // possible during a call, and turns into a meter when one starts.
    [[nodiscard]] core::MicrophoneCheck microphone_check() const noexcept;
    void check_microphone(core::MicrophoneCheck mode);

    // The cameras and screens the others in the call publish.
    [[nodiscard]] const QList<VideoTrackInfo>& video_tracks() const noexcept;
    [[nodiscard]] const VideoTrackInfo* video_track(const QString& member_id, core::VideoSource source) const;
    [[nodiscard]] VideoFeeds& feeds() const noexcept;

    // The others' screens the user chose to watch. A screen, and its sound, is received only once
    // chosen, until the user stops, the screen stops being shared, or the call ends.
    [[nodiscard]] bool watching_screen(const QString& member_id) const;
    void set_watching_screen(const QString& member_id, bool watching);

    // Watched screens shown in a window of their own, which the call view leaves them to.
    [[nodiscard]] bool screen_in_window(const QString& member_id) const;
    void set_screen_in_window(const QString& member_id, bool in_window);

    // How a member's screen sound plays, kept until the app quits. Muting keeps the volume.
    struct ScreenSound {
        float volume = 1;
        bool muted = false;
    };

    [[nodiscard]] ScreenSound screen_sound(const QString& member_id) const;
    void set_screen_sound(const QString& member_id, ScreenSound sound);
    void toggle_screen_sound(const QString& member_id);

    // How loud a user plays for the user, in percent from 0 to core::MAX_MEMBER_VOLUME, in every guild
    // they share; set before a call or during one, and kept between runs.
    [[nodiscard]] int member_volume(const QString& issuer, const QString& subject) const;
    void set_member_volume(const QString& issuer, const QString& subject, int percent);

signals:
    void call_changed();
    void states_changed(const QString& origin);
    void speakers_changed();
    void camera_changed();
    void screen_changed();
    void video_tracks_changed();
    void watched_screens_changed();
    void screen_sound_changed(const QString& member_id);
    void shareable_apps_changed(const QList<binguschat::ui::ShareableAppInfo>& apps);
    void processing_changed();
    void hardware_encoding_changed();
    void microphone_level(float level_db, bool open);
    void microphone_check_changed();
    void microphone_check_failed(const QString& message);

    // Ready to show in the status bar.
    void notice(const QString& message);

private:
    void connection_changed(const QString& origin, const QString& channel_id, core::VoiceConnection state, const QString& reason);
    void failed(quint64 request, const QString& code, const QString& message);

    // The user's camera or screen.
    struct OwnVideo {
        core::LocalVideoState state = core::LocalVideoState::OFF;
        bool wanted = false;
        quint64 request = 0;
    };

    [[nodiscard]] OwnVideo& own(core::VideoSource source) noexcept;
    [[nodiscard]] core::LocalVideoState shown_state(const OwnVideo& video) const noexcept;
    void stop_capture(core::VideoSource source);
    void video_state_changed(core::VideoSource source, core::LocalVideoState state);
    void stop_video(core::VideoSource source);
    void emit_changed(core::VideoSource source);
    void restore_processing(const QHash<QString, QString>& settings);
    void restore_hardware_encoding(const QHash<QString, QString>& settings);
    void save_processing();

    Bridge& bridge_;
    Phase phase_ = Phase::IDLE;
    QString call_origin_;
    QString call_channel_;
    bool muted_ = false;
    bool deafened_ = false;
    QSet<QString> speakers_;
    OwnVideo camera_;
    CameraCapture* capture_ = nullptr;
    OwnVideo screen_;
    ScreenOptions screen_options_;
    ScreenCapture* screen_capture_ = nullptr;
    VideoFeeds* feeds_ = nullptr;
    QTimer* save_timer_ = nullptr;
    QList<VideoTrackInfo> video_tracks_;
    QSet<QString> watched_screens_;
    QSet<QString> windowed_screens_;
    QHash<QString, ScreenSound> screen_sounds_;
    QHash<QString, int> member_volumes_;
    QHash<QString, QList<VoiceMemberState>> states_;
    Processing processing_;
    bool hardware_encoding_ = true;
    core::MicrophoneCheck check_ = core::MicrophoneCheck::OFF;
    quint64 check_request_ = 0;
};

} // namespace binguschat::ui
