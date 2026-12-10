// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"

#include <QWidget>

class QQuickWidget;

namespace binguschat::ui {

class AvatarStore;
class FoundPanel;
class GuildStore;
class MessageView;

// A channel's pinned messages, newest pin first, in a popup under the header's pin button. Nothing
// is asked for until it opens; then pages load as the list scrolls near its end, and pins made or
// removed meanwhile show at once. Clicking a pin shows the message in its channel.
class PinsPanel : public QWidget {
    Q_OBJECT

public:
    PinsPanel(Bridge& bridge, GuildStore& store, AvatarStore& avatars, QWidget* parent = nullptr);
    ~PinsPanel() override;

    // Shows the channel's pins, from the first page, with its top right corner just under `corner`.
    void open(const QString& origin, const QString& channel_id, QPoint corner);

    [[nodiscard]] QString origin() const;
    [[nodiscard]] QString channel_id() const;
    [[nodiscard]] QString status_text() const;
    [[nodiscard]] int pin_count() const;

signals:
    void message_chosen(const QString& origin, const QString& channel_id, const QString& message_id, const QString& cursor);

protected:
    void hideEvent(QHideEvent* event) override;

private:
    void request();
    void add_pins(const QList<PinnedMessage>& pins, bool more);
    void remove(const QString& message_id);
    void choose(const QString& message_id);
    void show_pin_menu(const QString& message_id, QPoint global);
    void refresh();

    Bridge& bridge_;
    GuildStore& store_;

    QString origin_;
    QString channel_id_;
    quint64 pending_ = 0;
    bool more_ = false;
    bool loaded_ = false;
    QString failure_;
    QString last_cursor_;
    QList<FoundMessage> pins_;

    FoundPanel* panel_;
    MessageView* view_;
    QQuickWidget* quick_;
};

} // namespace binguschat::ui
