// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"
#include "screen_capture.hpp"

#include <QDialog>
#include <QHash>
#include <QSet>
#include <QSize>

#include <vector>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QListWidget;
class QListWidgetItem;
class QSpinBox;
class QWidget;

namespace binguschat::ui {

class VideoTile;
class VoiceStore;

// Choosing how to share the screen, over a preview of it. The capture starts first: on Wayland the
// system's picker opens and the dialog shows once a screen or window is picked. Going live sends it
// to the call; anything else stops the capture.
class ScreenShareDialog : public QDialog {
    Q_OBJECT

public:
    // Stops sharing, or opens the dialog to start, raising the one already open.
    static void toggle(VoiceStore& voice, QWidget* parent);

    ScreenShareDialog(VoiceStore& voice, QWidget* parent);
    ~ScreenShareDialog() override;

    ScreenShareDialog(const ScreenShareDialog&) = delete;
    ScreenShareDialog& operator=(const ScreenShareDialog&) = delete;
    ScreenShareDialog(ScreenShareDialog&&) = delete;
    ScreenShareDialog& operator=(ScreenShareDialog&&) = delete;

    void done(int result) override;

private:
    void start_source();
    void update_choices();
    void show_apps(const QList<ShareableAppInfo>& apps);
    void app_toggled(QListWidgetItem* item);
    void go_live();

    [[nodiscard]] std::uint32_t max_height() const;
    [[nodiscard]] std::uint32_t fps() const;
    [[nodiscard]] std::uint32_t sent_height() const;
    [[nodiscard]] std::uint32_t automatic_kbps() const;

    VoiceStore& voice_;
    QComboBox* source_ = nullptr;
    std::vector<ScreenCapture::Source> sources_;
    VideoTile* preview_ = nullptr;
    QComboBox* resolution_ = nullptr;
    QComboBox* fps_ = nullptr;
    QButtonGroup* quality_ = nullptr;
    QCheckBox* automatic_ = nullptr;
    QSpinBox* kbps_ = nullptr;
    QCheckBox* audio_ = nullptr;
    QListWidget* apps_ = nullptr;
    QComboBox* audio_kbps_ = nullptr;
    bool all_apps_ = true;
    QSet<QString> chosen_;
    // The chosen applications, also once they stop playing, so they stay listed.
    QHash<QString, ShareableAppInfo> chosen_info_;
    QList<ShareableAppInfo> playing_;
    QDialogButtonBox* buttons_ = nullptr;
    QSize frame_size_;
    bool live_ = false;
};

} // namespace binguschat::ui
