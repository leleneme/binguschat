// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "search_panel.hpp"

#include "found_panel.hpp"
#include "guild_store.hpp"
#include "message_view.hpp"


#include <algorithm>
#include <utility>

namespace binguschat::ui {

namespace {

    QRegularExpression highlight_pattern(const QStringList& terms)
    {
        QStringList escaped;

        for (const QString& term : terms) {
            escaped.push_back(QRegularExpression::escape(term));
        }

        return QRegularExpression { escaped.join(u'|'), QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption };
    }

} // namespace

SearchPanel::SearchPanel(Bridge& bridge, GuildStore& store, AvatarStore& avatars, ToScreen to_screen, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , store_ { store }
    , panel_ { new FoundPanel { tr("Search Results"), QStringLiteral("search"), false, this } }
    , view_ { new MessageView { std::move(to_screen), true, this } }
{
    view_->set_avatars(&avatars);

    connect(panel_, &FoundPanel::close_requested, this, &SearchPanel::close_requested);
    connect(view_, &MessageView::newer_requested, this, &SearchPanel::load_more);

    connect(view_, &MessageView::message_chosen, this, [this](const QString& message_id) {
        auto found = std::ranges::find(results_, message_id, &FoundMessage::id);

        if (found != results_.end()) {
            emit message_chosen(origin_, found->channel_id, found->id, found->cursor);
        }
    });

    connect(&bridge_, &Bridge::messages_found, this, [this](quint64 id, const QString&, const QList<FoundMessage>& messages, bool more) {
        if (id != pending_) {
            return;
        }

        pending_ = 0;
        results_.append(messages);
        more_ = more && !messages.isEmpty();

        if (!messages.isEmpty()) {
            last_cursor_ = messages.back().cursor;
        }

        refresh();
    });

    connect(&bridge_, &Bridge::messages_search_failed, this, [this](quint64 id, const QString&, const QString& message) {
        if (id == pending_) {
            pending_ = 0;
            failure_ = message;
            refresh();
        }
    });
}

void SearchPanel::search(const QString& origin, const SearchQuery& query)
{
    clear();
    origin_ = origin;
    query_ = query;
    highlight_ = highlight_pattern(search_terms(query.text));

    const GuildEntry* guild = store_.find(origin_);
    view_->set_guild(guild ? guild->state : nullptr);
    request({ });
}

void SearchPanel::show_message(const QString& message)
{
    clear();
    failure_ = message;
    refresh();
}

void SearchPanel::clear()
{
    pending_ = 0;
    more_ = false;
    failure_.clear();
    last_cursor_.clear();
    results_.clear();
    view_->clear_messages();
    refresh();
}

QString SearchPanel::header_text() const
{
    return panel_->status().isEmpty() ? panel_->detail() : panel_->status();
}

int SearchPanel::result_count() const
{
    return static_cast<int>(results_.size());
}

bool SearchPanel::can_load_more() const
{
    return more_ && pending_ == 0 && failure_.isEmpty();
}

void SearchPanel::load_more()
{
    if (can_load_more()) {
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

    refresh();
}

void SearchPanel::refresh()
{
    auto count = static_cast<int>(results_.size());
    QString status;

    if (!failure_.isEmpty() && count == 0) {
        status = failure_;
    } else if (pending_ != 0 && count == 0) {
        status = tr("Searching…");
    } else if (count == 0 && !origin_.isEmpty()) {
        status = tr("No results");
    }

    panel_->set_status(status);
    panel_->set_detail(count == 0 ? QString { } : more_ ? tr("%1+ results").arg(count) : tr("%n result(s)", nullptr, count));

    if (count > 0 || pending_ == 0) {
        view_->set_found(results_, more_, highlight_);
    }
}

// The view's items let go of the panel before it goes.
MessageList* SearchPanel::list() const
{
    return view_->list();
}

void SearchPanel::set_shown(bool shown)
{
    if (shown != shown_) {
        shown_ = shown;
        emit shown_changed();
    }
}

SearchPanel::~SearchPanel()
{
    delete view_;
}

} // namespace binguschat::ui
