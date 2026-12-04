// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"
#include "search_query.hpp"

#include <QRegularExpression>
#include <QWidget>

class QLabel;
class QPushButton;
class QVBoxLayout;

namespace binguschat::ui {

class AvatarStore;
class GuildStore;

// The results of a message search, in a panel beside the messages. Pages are asked for one at a
// time; clicking a result names its channel.
class SearchPanel : public QWidget {
    Q_OBJECT

public:
    SearchPanel(Bridge& bridge, GuildStore& store, AvatarStore& avatars, QWidget* parent = nullptr);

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
    void close_requested();
    void message_chosen(const QString& origin, const QString& channel_id, const QString& message_id, const QString& cursor);

private:
    void request(const QString& before);
    void add_results(const QList<FoundMessage>& messages, bool more);
    void update_header();

    Bridge& bridge_;
    GuildStore& store_;
    AvatarStore& avatars_;

    QString origin_;
    SearchQuery query_;
    QRegularExpression highlight_;
    quint64 pending_ = 0;
    int count_ = 0;
    bool more_ = false;
    QString failure_;
    QString last_cursor_;

    QLabel* header_ = nullptr;
    QVBoxLayout* results_ = nullptr;
    QPushButton* more_button_ = nullptr;
};

} // namespace binguschat::ui
