// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"
#include "search_query.hpp"

#include <QRegularExpression>
#include "quick.hpp"

#include <QObject>
#include <QtQmlIntegration>

namespace binguschat::ui {

class AvatarStore;
class FoundPanel;
class MessageList;
class GuildStore;
class MessageView;

// The results of a message search, in a panel beside the messages, with what was searched for in
// bold. Pages load as the list scrolls near its end; clicking a result shows it in its channel.
class SearchPanel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by ClientPage")
    Q_MOC_INCLUDE("found_panel.hpp")
    Q_MOC_INCLUDE("message_list.hpp")

    Q_PROPERTY(binguschat::ui::MessageList* list READ list CONSTANT)
    Q_PROPERTY(binguschat::ui::FoundPanel* panel READ panel CONSTANT)
    Q_PROPERTY(bool shown READ shown NOTIFY shown_changed)

public:
    SearchPanel(Bridge& bridge, GuildStore& store, AvatarStore& avatars, ToScreen to_screen, QObject* parent = nullptr);

    [[nodiscard]] MessageList* list() const;
    [[nodiscard]] FoundPanel* panel() const noexcept { return panel_; }

    [[nodiscard]] bool shown() const noexcept { return shown_; }
    void set_shown(bool shown);
    ~SearchPanel() override;

    // Replaces what is shown with the first page of a new search.
    void search(const QString& origin, const SearchQuery& query);

    // Replaces what is shown with a message instead of results.
    void show_message(const QString& message);

    // Forgets the results and anything still on its way.
    void clear();

    [[nodiscard]] QString header_text() const;
    [[nodiscard]] int result_count() const;
    [[nodiscard]] bool can_load_more() const;

    void load_more();

signals:
    void shown_changed();
    void close_requested();
    void message_chosen(const QString& origin, const QString& channel_id, const QString& message_id, const QString& cursor);

private:
    void request(const QString& before);
    void refresh();

    Bridge& bridge_;
    GuildStore& store_;

    QString origin_;
    SearchQuery query_;
    QRegularExpression highlight_;
    quint64 pending_ = 0;
    bool more_ = false;
    QString failure_;
    QString last_cursor_;
    QList<FoundMessage> results_;

    bool shown_ = false;
    FoundPanel* panel_;
    MessageView* view_;
};

} // namespace binguschat::ui
