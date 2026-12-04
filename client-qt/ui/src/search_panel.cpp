// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "search_panel.hpp"

#include "guild_store.hpp"
#include "message_card.hpp"
#include "style.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QVBoxLayout>

namespace binguschat::ui {

SearchPanel::SearchPanel(Bridge& bridge, GuildStore& store, AvatarStore& avatars, QWidget* parent)
    : QWidget { parent }
    , bridge_ { bridge }
    , store_ { store }
    , avatars_ { avatars }
{
    setObjectName("search_panel");
    setAttribute(Qt::WA_StyledBackground);
    setMinimumWidth(240);

    header_ = new QLabel { this };
    header_->setObjectName("search_header");
    header_->setTextFormat(Qt::PlainText);
    header_->setFont(bold_font(header_->font()));
    header_->setWordWrap(true);

    auto* head = new QHBoxLayout;
    head->setContentsMargins(10, 4, 8, 4);
    head->addWidget(header_, 1);

    auto* body = new QWidget;
    results_ = new QVBoxLayout { body };
    results_->setContentsMargins(0, 0, 0, 0);
    results_->setSpacing(0);

    more_button_ = new QPushButton { tr("Load More"), body };
    more_button_->setObjectName("search_more");
    more_button_->hide();
    results_->addWidget(more_button_);
    results_->addStretch(1);

    auto* scroll = new QScrollArea { this };
    scroll->setObjectName("search_results");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(body);

    auto* line = new QFrame { this };
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(head);
    layout->addWidget(line);
    layout->addWidget(scroll, 1);

    connect(more_button_, &QPushButton::clicked, this, &SearchPanel::load_more);

    auto* escape = new QShortcut { QKeySequence { Qt::Key_Escape }, this };
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, this, &SearchPanel::close_requested);

    connect(&bridge_, &Bridge::messages_found, this,
        [this](quint64 id, const QString&, const QList<FoundMessage>& messages, bool more) {
            if (id == pending_) {
                pending_ = 0;
                add_results(messages, more);
            }
        });

    connect(&bridge_, &Bridge::messages_search_failed, this, [this](quint64 id, const QString&, const QString& message) {
        if (id == pending_) {
            pending_ = 0;
            failure_ = message;
            more_button_->setText(tr("Load More"));
            more_button_->setEnabled(true);
            update_header();
        }
    });
}

void SearchPanel::search(const QString& origin, const SearchQuery& query)
{
    clear();
    origin_ = origin;
    query_ = query;
    terms_ = search_terms(query.text);
    request({ });
}

void SearchPanel::show_message(const QString& message)
{
    clear();
    failure_ = message;
    update_header();
}

void SearchPanel::clear()
{
    pending_ = 0;
    count_ = 0;
    more_ = false;
    failure_.clear();
    last_cursor_.clear();
    more_button_->hide();

    while (QLayoutItem* item = results_->takeAt(0)) {
        if (item->widget() != more_button_) {
            delete item->widget();
        }

        delete item;
    }

    results_->addWidget(more_button_);
    results_->addStretch(1);
    update_header();
}

QString SearchPanel::header_text() const
{
    return header_->text();
}

int SearchPanel::result_count() const
{
    return count_;
}

bool SearchPanel::can_load_more() const
{
    return more_ && pending_ == 0;
}

void SearchPanel::load_more()
{
    if (can_load_more()) {
        more_button_->setText(tr("Loading…"));
        more_button_->setEnabled(false);
        request(last_cursor_);
    }
}

void SearchPanel::request(const QString& before)
{
    failure_.clear();
    pending_ = bridge_.search_messages(origin_, query_.text, query_.author_ids, query_.channel_ids, query_.mentions, query_.has, before);

    if (pending_ == 0) {
        failure_ = tr("The search could not be started.");
    }

    update_header();
}

void SearchPanel::add_results(const QList<FoundMessage>& messages, bool more)
{
    const GuildEntry* guild = store_.find(origin_);
    GuildStatePtr state = guild ? guild->state : nullptr;

    // Between the results and the Load More row, which is last but for the stretch.
    int position = results_->count() - 2;

    for (const FoundMessage& message : messages) {
        auto* result = new MessageCard { message, state, terms_, avatars_, results_->parentWidget() };

        connect(result, &MessageCard::clicked, this, [this, message] { emit message_chosen(origin_, message.channel_id, message.id, message.cursor); });
        results_->insertWidget(position++, result);
    }

    count_ += static_cast<int>(messages.size());
    more_ = more && !messages.isEmpty();

    if (!messages.isEmpty()) {
        last_cursor_ = messages.back().cursor;
    }

    more_button_->setText(tr("Load More"));
    more_button_->setEnabled(true);
    more_button_->setVisible(more_);
    update_header();
}

void SearchPanel::update_header()
{
    if (!failure_.isEmpty()) {
        header_->setText(failure_);
    } else if (pending_ != 0 && count_ == 0) {
        header_->setText(tr("Searching…"));
    } else if (count_ == 0) {
        header_->setText(tr("No results"));
    } else {
        header_->setText(count_ == 1 ? tr("1 result") : more_ ? tr("%1+ results").arg(count_) : tr("%1 results").arg(count_));
    }
}

} // namespace binguschat::ui

