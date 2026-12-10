// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"

#include "quick.hpp"

#include <QObject>
#include <QPointF>
#include <QtQmlIntegration>

namespace binguschat::ui {

class AvatarStore;
class FoundPanel;
class GuildStore;
class MessageList;
class MessageView;

// A channel's pinned messages, newest pin first, in a popup under the header's pin button. Nothing
// is asked for until it opens; then pages load as the list scrolls near its end, and pins made or
// removed meanwhile show at once. Clicking a pin shows the message in its channel.
class PinsPanel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by ClientPage")
    Q_MOC_INCLUDE("found_panel.hpp")
    Q_MOC_INCLUDE("message_list.hpp")

    Q_PROPERTY(binguschat::ui::MessageList* list READ list CONSTANT)
    Q_PROPERTY(binguschat::ui::FoundPanel* panel READ panel CONSTANT)

    // Set by the QML too, when the popup closes.
    Q_PROPERTY(bool shown READ shown WRITE set_shown NOTIFY shown_changed)

    // Where the popup's top right corner goes, in the scene.
    Q_PROPERTY(QPointF corner READ corner NOTIFY shown_changed)

public:
    PinsPanel(Bridge& bridge, GuildStore& store, AvatarStore& avatars, ToScreen to_screen, QObject* parent = nullptr);

    // Shows the channel's pins, from the first page, with the popup's top right corner at `corner`.
    void open(const QString& origin, const QString& channel_id, QPointF corner);

    [[nodiscard]] MessageList* list() const;
    [[nodiscard]] FoundPanel* panel() const noexcept { return panel_; }
    [[nodiscard]] bool shown() const noexcept { return shown_; }
    void set_shown(bool shown);

    // Opens it, or closes it when it is open or was just closed by the same click.
    void toggle(const QString& origin, const QString& channel_id, QPointF corner);
    [[nodiscard]] QPointF corner() const noexcept { return corner_; }

    [[nodiscard]] QString origin() const;
    [[nodiscard]] QString channel_id() const;
    [[nodiscard]] QString status_text() const;
    [[nodiscard]] int pin_count() const;

signals:
    void message_chosen(const QString& origin, const QString& channel_id, const QString& message_id, const QString& cursor);
    void shown_changed();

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

    bool shown_ = false;
    QPointF corner_;

    // The press it closed on, which the pin button's click then must not open it again for.
    quint64 closed_on_press_ = 0;

    FoundPanel* panel_;
    MessageView* view_;
};

} // namespace binguschat::ui
