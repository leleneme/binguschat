// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"
#include "screen_capture.hpp"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QSize>
#include <QStringList>
#include <QVariantList>
#include <QtQmlIntegration>

#include <vector>

class QQuickView;
class QWidget;

namespace binguschat::ui {

class VideoItem;
class VoiceStore;

// Choosing how to share the screen, over a preview of it, in a window of its own. The capture starts
// first: on Wayland the system's picker opens and the window shows once a screen or window is picked.
// Going live sends it to the call; anything else stops the capture.
class ScreenShareDialog : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Opened by ScreenShareDialog::toggle")

    // The screens and windows to choose from; empty when the system's picker chooses.
    Q_PROPERTY(QStringList sources READ sources CONSTANT)
    Q_PROPERTY(int source READ source WRITE set_source NOTIFY changed)

    // The first frame of what is shared has arrived.
    Q_PROPERTY(bool ready READ ready NOTIFY changed)

    // The size of what is shared, as "2560×1440"; empty until the first frame.
    Q_PROPERTY(QString source_size READ source_size NOTIFY changed)

    Q_PROPERTY(int resolution READ resolution WRITE set_resolution NOTIFY changed)
    Q_PROPERTY(int rate READ rate WRITE set_rate NOTIFY changed)
    Q_PROPERTY(bool motion READ motion WRITE set_motion NOTIFY changed)

    // The bitrate in kbps, which follows the resolution and frame rate while automatic.
    Q_PROPERTY(bool automatic READ automatic WRITE set_automatic NOTIFY changed)
    Q_PROPERTY(int kbps READ kbps WRITE set_kbps NOTIFY changed)
    Q_PROPERTY(int min_kbps READ min_kbps CONSTANT)
    Q_PROPERTY(int max_kbps READ max_kbps CONSTANT)

    // Whether sound can go with the screen on this system.
    Q_PROPERTY(bool audio_available READ audio_available CONSTANT)
    Q_PROPERTY(bool audio READ audio WRITE set_audio NOTIFY changed)
    Q_PROPERTY(bool all_apps READ all_apps WRITE set_all_apps NOTIFY changed)

    // The applications whose sound can go: { key, name, icon, chosen, playing }, by name.
    Q_PROPERTY(QVariantList apps READ apps NOTIFY apps_changed)

    Q_PROPERTY(QStringList audio_rates READ audio_rates CONSTANT)
    Q_PROPERTY(int audio_rate READ audio_rate WRITE set_audio_rate NOTIFY changed)

public:
    // Stops sharing, or opens the window to start, raising the one already open.
    static void toggle(VoiceStore& voice, QWidget* parent);

    ScreenShareDialog(VoiceStore& voice, QWidget* parent);
    ~ScreenShareDialog() override;

    ScreenShareDialog(const ScreenShareDialog&) = delete;
    ScreenShareDialog& operator=(const ScreenShareDialog&) = delete;
    ScreenShareDialog(ScreenShareDialog&&) = delete;
    ScreenShareDialog& operator=(ScreenShareDialog&&) = delete;

    [[nodiscard]] QStringList sources() const { return source_names_; }
    [[nodiscard]] int source() const noexcept { return source_; }
    void set_source(int source);
    [[nodiscard]] bool ready() const noexcept { return frame_size_.isValid(); }
    [[nodiscard]] QString source_size() const;
    [[nodiscard]] int resolution() const noexcept { return resolution_; }
    void set_resolution(int resolution);
    [[nodiscard]] int rate() const noexcept { return rate_; }
    void set_rate(int rate);
    [[nodiscard]] bool motion() const noexcept { return motion_; }
    void set_motion(bool motion);
    [[nodiscard]] bool automatic() const noexcept { return automatic_; }
    void set_automatic(bool automatic);
    [[nodiscard]] int kbps() const;
    void set_kbps(int kbps);
    [[nodiscard]] static int min_kbps() noexcept;
    [[nodiscard]] static int max_kbps() noexcept;
    [[nodiscard]] static bool audio_available() noexcept;
    [[nodiscard]] bool audio() const noexcept { return audio_; }
    void set_audio(bool audio);
    [[nodiscard]] bool all_apps() const noexcept { return all_apps_; }
    void set_all_apps(bool all);
    [[nodiscard]] QVariantList apps() const;
    [[nodiscard]] QStringList audio_rates() const;
    [[nodiscard]] int audio_rate() const noexcept { return audio_rate_; }
    void set_audio_rate(int rate);

    Q_INVOKABLE void choose_app(const QString& key, bool chosen);
    Q_INVOKABLE void attach_preview(binguschat::ui::VideoItem* item);
    Q_INVOKABLE void go_live();
    Q_INVOKABLE void close();

signals:
    void changed();
    void apps_changed();

private:
    void start_source();
    void show_apps(const QList<ShareableAppInfo>& apps);

    [[nodiscard]] std::uint32_t max_height() const;
    [[nodiscard]] std::uint32_t fps() const;
    [[nodiscard]] std::uint32_t automatic_kbps() const;

    VoiceStore& voice_;
    QQuickView* view_;
    QPointer<VideoItem> preview_;

    QStringList source_names_;
    std::vector<ScreenCapture::Source> sources_;
    int source_ = 0;

    QSize frame_size_;
    int resolution_;
    int rate_;
    bool motion_ = false;
    bool automatic_ = true;
    int kbps_ = 0;
    bool audio_;
    bool all_apps_ = true;
    int audio_rate_;

    QSet<QString> chosen_;

    // The chosen applications, also once they stop playing, so they stay listed.
    QHash<QString, ShareableAppInfo> chosen_info_;
    QList<ShareableAppInfo> playing_;

    bool live_ = false;
    bool closed_ = false;
};

} // namespace binguschat::ui
