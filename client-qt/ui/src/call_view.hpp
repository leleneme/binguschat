// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QString>
#include <QWidget>

class QQuickWidget;

namespace binguschat::ui {

class AvatarStore;
class Bridge;
class CallScene;
class GuildStore;
class VoiceStore;

// A voice channel, drawn by CallStage.qml: a tile for everyone in it, showing their camera when it
// is on, a tile beside it for the screen they share, and the call's buttons. Clicking a tile pins it
// large above the others.
class CallView : public QWidget {
    Q_OBJECT

public:
    // `view` numbers this view's watches apart from other views of the same call.
    CallView(Bridge& bridge, GuildStore& store, VoiceStore& voice, AvatarStore& avatars, quint64 view, QWidget* parent = nullptr);
    ~CallView() override;

    CallView(const CallView&) = delete;
    CallView& operator=(const CallView&) = delete;
    CallView(CallView&&) = delete;
    CallView& operator=(CallView&&) = delete;

    // Empty shows nothing.
    void show_channel(const QString& origin, const QString& channel_id);

    // The guild's members or channels changed.
    void refresh();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void update_on_screen();

    CallScene* scene_ = nullptr;
    QQuickWidget* quick_ = nullptr;
    QObject* filtered_window_ = nullptr;
};

} // namespace binguschat::ui
