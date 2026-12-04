// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"

#include <QFrame>

class QLabel;
class QScrollArea;
class QVBoxLayout;

namespace binguschat::ui {

class AvatarStore;
class GuildStore;
class MessageCard;

// A channel's pinned messages, newest pin first, in a popup under the header's pin button. Nothing
// is asked for until it opens; then pages load as the list scrolls near its end, and pins made or
// removed meanwhile show at once. Clicking a pin shows the message in its channel.
class PinsPanel : public QFrame {
    Q_OBJECT

public:
    PinsPanel(Bridge& bridge, GuildStore& store, AvatarStore& avatars, QWidget* parent = nullptr);

    // Shows the channel's pins, from the first page, under `anchor`'s bottom right corner.
    void open(const QString& origin, const QString& channel_id, QWidget* anchor);

    [[nodiscard]] QString origin() const;
    [[nodiscard]] QString channel_id() const;
    [[nodiscard]] QString status_text() const;
    [[nodiscard]] int pin_count() const;

signals:
    void message_chosen(const QString& origin, const QString& channel_id, const QString& message_id, const QString& cursor);

protected:
    void hideEvent(QHideEvent* event) override;

private:
    struct Entry {
        QString message_id;
        QString message_cursor;
        MessageCard* card = nullptr;
    };

    void request();
    void add_pins(const QList<PinnedMessage>& pins, bool more);
    void insert(int position, const PinnedMessage& pin);
    void remove(const QString& message_id);
    void load_more_if_near_end();
    void show_pin_menu(const Entry& entry, QPoint global);
    void update_status();

    Bridge& bridge_;
    GuildStore& store_;
    AvatarStore& avatars_;

    QString origin_;
    QString channel_id_;
    quint64 pending_ = 0;
    bool more_ = false;
    bool loaded_ = false;
    QString failure_;
    QString last_cursor_;
    QList<Entry> entries_;

    QLabel* status_ = nullptr;
    QScrollArea* scroll_ = nullptr;
    QVBoxLayout* list_ = nullptr;
};

} // namespace binguschat::ui
