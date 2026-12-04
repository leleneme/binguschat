// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "channel_tab.hpp"

#include "attachment_previews.hpp"
#include "attachment_save.hpp"
#include "avatar.hpp"
#include "composer.hpp"
#include "emoji_picker.hpp"
#include "guild_store.hpp"
#include "icons.hpp"
#include "image_viewer.hpp"
#include "message_model.hpp"
#include "message_view.hpp"
#include "settings_common.hpp"
#include "style.hpp"

#include <QClipboard>
#include <QDragEnterEvent>
#include <QGuiApplication>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <ranges>
#include <utility>

namespace binguschat::ui {

namespace {

    using namespace std::chrono_literals;

    constexpr auto DRAFT_DELAY = 1s;

    // Channels a tab remembers for Back.
    constexpr qsizetype MAX_HISTORY = 100;

    QString channel_key(const QString& origin, const QString& channel_id)
    {
        return origin + u'\n' + channel_id;
    }

    QLabel* muted_label(QWidget* parent)
    {
        auto* label = new QLabel { parent };
        label->setTextFormat(Qt::PlainText);
        label->setForegroundRole(QPalette::PlaceholderText);
        return label;
    }

    const core::Channel* find_channel(const GuildEntry* guild, const QString& channel_id)
    {
        if (guild == nullptr || !guild->state || channel_id.isEmpty()) {
            return nullptr;
        }

        auto found = std::ranges::find(guild->state->channels, channel_id.toStdString(), &core::Channel::id);
        return found == guild->state->channels.end() ? nullptr : &*found;
    }

} // namespace

OpenChannels::OpenChannels(Bridge& bridge)
    : bridge_ { bridge }
{
}

quint64 OpenChannels::acquire(const QString& origin, const QString& channel_id)
{
    ++counts_[channel_key(origin, channel_id)];
    return bridge_.open_channel(origin, channel_id);
}

void OpenChannels::release(const QString& origin, const QString& channel_id)
{
    QString key = channel_key(origin, channel_id);
    auto found = counts_.find(key);

    if (found == counts_.end()) {
        return;
    }

    if (--*found == 0) {
        counts_.erase(found);
        bridge_.close_channel(origin, channel_id);
    }
}

quint64 OpenChannels::reload(const QString& origin, const QString& channel_id)
{
    return bridge_.open_channel(origin, channel_id);
}

DraftStore::DraftStore(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
{
    connect(&bridge_, &Bridge::draft_restored, this, [this](const QString& origin, const QString& channel_id, const QString& text) {
        if (text.isEmpty()) {
            return;
        }

        texts_.insert(channel_key(origin, channel_id), text);
        emit restored(origin, channel_id, text);
    });

    connect(&bridge_, &Bridge::signed_out, this, [this](const QString&, bool requested) {
        if (requested) {
            texts_.clear();
            files_.clear();
            emit cleared();
        }
    });
}

QString DraftStore::text(const QString& origin, const QString& channel_id) const
{
    return texts_.value(channel_key(origin, channel_id));
}

QStringList DraftStore::files(const QString& origin, const QString& channel_id) const
{
    return files_.value(channel_key(origin, channel_id));
}

void DraftStore::save(const QString& origin, const QString& channel_id, const QString& text, const QStringList& files)
{
    QString key = channel_key(origin, channel_id);

    if (files.isEmpty()) {
        files_.remove(key);
    } else {
        files_.insert(key, files);
    }

    if (text == texts_.value(key)) {
        return;
    }

    if (text.isEmpty()) {
        texts_.remove(key);
    } else {
        texts_.insert(key, text);
    }

    bridge_.save_draft(origin, channel_id, text);
}

ChannelTab::ChannelTab(Bridge& bridge, GuildStore& store, OpenChannels& channels, DraftStore& drafts, AvatarStore& avatars, QWidget* parent)
    : QWidget { parent }
    , bridge_ { bridge }
    , store_ { store }
    , channels_ { channels }
    , drafts_ { drafts }
{
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);

    message_status_ = muted_label(this);
    message_status_->setObjectName("message_status");
    message_status_->setWordWrap(true);
    message_status_->setContentsMargins(16, 4, 16, 4);
    message_status_->hide();

    message_stack_ = new QStackedWidget { this };

    notice_page_ = new QWidget { message_stack_ };
    notice_ = muted_label(notice_page_);
    notice_->setObjectName("notice");
    notice_->setAlignment(Qt::AlignCenter);
    notice_->setWordWrap(true);

    notice_button_ = new QPushButton { notice_page_ };
    notice_button_->setObjectName("notice_button");
    notice_button_->hide();

    auto* notice_layout = new QVBoxLayout { notice_page_ };
    notice_layout->addStretch();
    notice_layout->addWidget(notice_);
    notice_layout->addWidget(notice_button_, 0, Qt::AlignCenter);
    notice_layout->addStretch();

    message_view_ = new MessageView { message_stack_ };
    message_view_->setObjectName("messages");
    message_view_->viewport()->setBackgroundRole(QPalette::Base);
    message_view_->set_avatars(&avatars);
    previews_ = new AttachmentPreviews { bridge_, this };
    message_view_->set_previews(previews_);

    message_stack_->addWidget(notice_page_);
    message_stack_->addWidget(message_view_);

    composer_ = new Composer { this };
    composer_->set_paste_directory(bridge_.pasted_directory());
    composer_->set_avatars(&avatars);
    composer_->hide();

    // Files dropped anywhere on the channel go with the next message.
    setAcceptDrops(true);

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(message_status_);
    layout->addWidget(message_stack_, 1);

    // Above the composer, its height kept while nobody types so the messages do not jump.
    typing_ = muted_label(this);
    typing_->setObjectName("typing");
    typing_->setTextFormat(Qt::RichText);
    typing_->setContentsMargins(16, 2, 16, 0);
    typing_->setFont(scaled_font(typing_->font(), 0.85));
    typing_->setFixedHeight(typing_->fontMetrics().height() + 2);
    typing_->hide();
    layout->addWidget(typing_);
    layout->addWidget(composer_);

    draft_timer_ = new QTimer { this };
    draft_timer_->setSingleShot(true);
    draft_timer_->setInterval(DRAFT_DELAY);

    connect(draft_timer_, &QTimer::timeout, this, &ChannelTab::save_draft);
    connect(composer_, &Composer::draft_changed, draft_timer_, qOverload<>(&QTimer::start));

    connect(composer_, &Composer::draft_changed, this, [this] {
        if (!origin_.isEmpty() && !channel_id_.isEmpty() && !composer_->draft().trimmed().isEmpty()) {
            bridge_.send_typing(origin_, channel_id_);
        }
    });

    connect(&bridge_, &Bridge::typing_changed, this, [this](const QString& origin, const QString& channel_id, const QStringList& member_ids) {
        if (member_ids.isEmpty()) {
            typists_.remove({ origin, channel_id });
        } else {
            typists_.insert({ origin, channel_id }, member_ids);
        }

        if (origin == origin_ && channel_id == channel_id_) {
            update_typing();
        }
    });
    connect(composer_, &Composer::send_requested, this, &ChannelTab::send);
    connect(composer_, &Composer::edit_requested, this, &ChannelTab::edit);
    connect(composer_, &Composer::edit_last_requested, this, &ChannelTab::edit_last);
    connect(composer_, &Composer::notice, this, &ChannelTab::status_message);
    connect(composer_, &Composer::picture_requested, this, &ChannelTab::view_picture);

    connect(&drafts_, &DraftStore::restored, this, [this](const QString& origin, const QString& channel_id, const QString& text) {
        if (origin == origin_ && channel_id == channel_id_ && composer_->draft().isEmpty() && !composer_->editing()) {
            composer_->set_draft(text);
        }
    });

    connect(&drafts_, &DraftStore::cleared, this, [this] {
        draft_timer_->stop();
        composer_->cancel_edit();
        composer_->cancel_reply();
        composer_->set_draft({ });
        composer_->clear_files();
    });

    connect(notice_button_, &QPushButton::clicked, this, [this] {
        if (origin_.isEmpty()) {
            emit join_requested();
        } else if (!open_failure_.isEmpty()) {
            open_failure_.clear();
            channels_.reload(open_origin_, open_channel_);
            update_notice();
        } else {
            bridge_.refresh_guild(origin_);
        }
    });

    connect(&bridge_, &Bridge::channel_messages_changed, this, &ChannelTab::messages_changed);
    connect(&bridge_, &Bridge::channel_messages_failed, this, &ChannelTab::messages_failed);

    connect(&bridge_, &Bridge::events_dropped, this, [this] {
        if (!open_channel_.isEmpty()) {
            channels_.reload(open_origin_, open_channel_);
        }
    });

    connect(&bridge_, &Bridge::message_action_done, this, [this](quint64 request) {
        deletes_.remove(request);
        edits_.remove(request);
        reactions_.remove(request);
        sends_.remove(request);
        pins_.remove(request);
    });

    connect(&bridge_, &Bridge::message_action_failed, this, [this](quint64 request, const QString& message) {
        if (deletes_.remove(request)) {
            emit status_message(tr("Could not delete the message: %1").arg(message));
        } else if (edits_.remove(request)) {
            emit status_message(tr("Could not edit the message: %1").arg(message));
        } else if (sends_.remove(request)) {
            emit status_message(tr("Could not send the message: %1").arg(message));
        } else if (reactions_.remove(request)) {
            emit status_message(tr("Could not react: %1").arg(message));
        } else if (auto pinning = pins_.find(request); pinning != pins_.end()) {
            emit status_message(pinning.value() ? tr("Could not pin the message: %1").arg(message) : tr("Could not unpin the message: %1").arg(message));
            pins_.erase(pinning);
        }
    });

    // The save dialog runs its own event loop: not inside the delivery of events.
    connect(&bridge_, &Bridge::attachment_ready, this, [this](quint64 request, const QString& path) {
        if (auto name = downloads_.take(request); !name.isEmpty()) {
            QTimer::singleShot(0, this, [this, path, name] { save_file(path, name); });
        }
    });

    connect(&bridge_, &Bridge::attachment_failed, this, [this](quint64 request, const QString& message) {
        if (auto name = downloads_.take(request); !name.isEmpty()) {
            emit status_message(tr("Could not download %1: %2").arg(name, message));
        }
    });

    connect(message_view_, &MessageView::older_requested, this, &ChannelTab::request_older);
    connect(message_view_, &MessageView::newer_requested, this, &ChannelTab::request_newer);
    connect(message_view_, &MessageView::latest_requested, this, &ChannelTab::request_latest);
    connect(message_view_, &MessageView::attachment_clicked, this, &ChannelTab::save_attachment);
    connect(message_view_, &MessageView::picture_clicked, this, &ChannelTab::view_picture);
    connect(message_view_, &MessageView::author_clicked, this, [this](const QString& member_id, QPoint global) { emit author_clicked(origin_, member_id, global); });

    connect(message_view_, &MessageView::reply_clicked, this, [this](const QString& message_id, const QString& cursor) {
        if (!cursor.isEmpty()) {
            show_message(open_origin_, open_channel_, message_id, cursor);
        }
    });
    connect(message_view_, &MessageView::pins_requested, this, &ChannelTab::pins_requested);
    connect(message_view_, &MessageView::reaction_clicked, this, &ChannelTab::react);
    connect(message_view_, &MessageView::add_reaction_clicked, this, &ChannelTab::choose_reaction);
    connect(message_view_, &MessageView::author_opened, this, [this](const QString& member_id) { emit author_opened(origin_, member_id); });
    connect(message_view_, &QWidget::customContextMenuRequested, this, &ChannelTab::show_message_menu);

    update_composer();
    update_notice();
}

ChannelTab::~ChannelTab()
{
    save_draft();
    close_channel();
}

QString ChannelTab::origin() const
{
    return origin_;
}

QString ChannelTab::channel_id() const
{
    return channel_id_;
}

void ChannelTab::show_channel(const QString& origin, const QString& channel_id)
{
    if (origin == origin_ && channel_id == channel_id_) {
        return;
    }

    if (!channel_id_.isEmpty()) {
        back_.push_back({ origin_, channel_id_ });
        forward_.clear();

        if (back_.size() > MAX_HISTORY) {
            back_.removeFirst();
        }

        emit history_changed();
    }

    go_to(origin, channel_id);
}

void ChannelTab::show_message(const QString& origin, const QString& channel_id, const QString& message_id, const QString& cursor)
{
    show_channel(origin, channel_id);

    if (origin != open_origin_ || channel_id != open_channel_) {
        return;
    }

    QString key = QStringLiteral("m:") + message_id;

    if (message_view_->messages()->find(key) >= 0) {
        reveal_.clear();
        around_request_ = 0;
        message_view_->reveal(key);
        return;
    }

    reveal_ = key;
    around_request_ = bridge_.load_messages_around(origin, channel_id, cursor);
}

bool ChannelTab::can_go_back() const
{
    return !back_.isEmpty();
}

bool ChannelTab::can_go_forward() const
{
    return !forward_.isEmpty();
}

void ChannelTab::go_back()
{
    step(back_, forward_);
}

void ChannelTab::go_forward()
{
    step(forward_, back_);
}

void ChannelTab::clear_history()
{
    back_.clear();
    forward_.clear();
    emit history_changed();
}

// Places in guilds since left are passed over.
void ChannelTab::step(QList<Place>& from, QList<Place>& to)
{
    while (!from.isEmpty()) {
        Place place = from.takeLast();

        if (store_.find(place.origin) == nullptr) {
            continue;
        }

        if (!channel_id_.isEmpty()) {
            to.push_back({ origin_, channel_id_ });
        }

        go_to(place.origin, place.channel_id);
        break;
    }

    emit history_changed();
}

void ChannelTab::go_to(const QString& origin, const QString& channel_id)
{
    if (origin == origin_ && channel_id == channel_id_) {
        return;
    }

    // An edit or a reply belongs to the channel it started in.
    composer_->cancel_edit();
    composer_->cancel_reply();
    save_draft();

    origin_ = origin;
    channel_id_ = channel_id;

    open_channel();
    load_draft();
    update_composer();
    update_notice();
}

QString ChannelTab::title() const
{
    if (const core::Channel* channel = find_channel(store_.find(origin_), channel_id_)) {
        return QStringLiteral("#") + QString::fromStdString(channel->name);
    }

    return tr("New Tab");
}

QString ChannelTab::full_title() const
{
    const GuildEntry* guild = store_.find(origin_);

    if (guild == nullptr) {
        return { };
    }

    if (const core::Channel* channel = find_channel(guild, channel_id_)) {
        return QStringLiteral("#%1 — %2").arg(QString::fromStdString(channel->name), guild->name());
    }

    return guild->name();
}

void ChannelTab::guild_changed(const QString& origin)
{
    if (origin != origin_) {
        return;
    }

    const GuildEntry* guild = store_.find(origin);

    if (guild != nullptr && guild->state && !open_channel_.isEmpty()) {
        message_view_->set_guild(guild->state);
    }

    // The channel may have appeared with the guild's state.
    if (open_channel_.isEmpty()) {
        open_channel();
    }

    update_composer();
    update_notice();
}

void ChannelTab::set_self_avatar(const QString& file)
{
    message_view_->set_self_avatar(file);
    composer_->set_self_avatar(file);
}

MessageView* ChannelTab::messages() const noexcept
{
    return message_view_;
}

Composer* ChannelTab::composer() const noexcept
{
    return composer_;
}

QString ChannelTab::notice_text() const
{
    return message_stack_->currentWidget() == notice_page_ ? notice_->text() : QString { };
}

QString ChannelTab::message_status() const
{
    return message_status_->isHidden() ? QString { } : message_status_->text();
}

void ChannelTab::update_notice()
{
    const GuildEntry* guild = store_.find(origin_);
    const core::Channel* channel = find_channel(guild, channel_id_);

    notice_button_->hide();

    if (origin_.isEmpty()) {
        notice_->setText(store_.origins().isEmpty() ? tr("You have not joined any guild yet.") : QString { });
        notice_button_->setText(tr("Join a Guild…"));
        notice_button_->setVisible(store_.origins().isEmpty());
    } else if (guild != nullptr && !guild->state && guild->status == GuildEntry::Status::FAILED) {
        notice_->setText(tr("Could not load %1.\n%2").arg(guild->name(), guild->failure));
        notice_button_->setText(tr("Try Again"));
        notice_button_->show();
    } else if (guild == nullptr || !guild->state) {
        notice_->setText(guild != nullptr ? tr("Loading %1…").arg(guild->name()) : tr("Loading…"));
    } else if (guild->state->channels.empty()) {
        notice_->setText(tr("There are no channels you can see in this guild."));
    } else if (channel != nullptr && !open_failure_.isEmpty()) {
        notice_->setText(tr("Could not load messages.\n%1").arg(open_failure_));
        notice_button_->setText(tr("Try Again"));
        notice_button_->show();
    } else if (channel != nullptr) {
        notice_->setText(tr("Loading messages…"));
    } else {
        notice_->setText(tr("Choose a channel."));
    }

    bool loaded = channel != nullptr && message_view_->messages()->messages() != nullptr;
    message_stack_->setCurrentWidget(loaded ? static_cast<QWidget*>(message_view_) : notice_page_);

    if (!loaded) {
        set_message_status({ });
    }

    emit title_changed();
}

void ChannelTab::update_composer()
{
    const GuildEntry* guild = store_.find(origin_);
    GuildStatePtr state = guild != nullptr ? guild->state : GuildStatePtr { };

    if (state != composer_state_ || channel_id_ != composer_channel_) {
        composer_state_ = state;
        composer_channel_ = channel_id_;
        composer_->set_channel(state, channel_id_);
    }

    composer_->setVisible(find_channel(guild, channel_id_) != nullptr);
    update_typing();
}

void ChannelTab::open_channel()
{
    close_channel();

    // Only channels the guild has: a restored tab waits for the guild's state.
    if (find_channel(store_.find(origin_), channel_id_) == nullptr) {
        return;
    }

    open_origin_ = origin_;
    open_channel_ = channel_id_;

    if (const GuildEntry* guild = store_.find(origin_); guild != nullptr && guild->state) {
        message_view_->set_guild(guild->state);
    }

    if (channels_.acquire(origin_, channel_id_) == 0) {
        open_failure_ = tr("Binguschat is busy. Try again.");
    }
}

void ChannelTab::close_channel()
{
    if (!open_channel_.isEmpty()) {
        channels_.release(open_origin_, open_channel_);
    }

    open_origin_.clear();
    open_channel_.clear();
    older_request_ = 0;
    older_first_.clear();
    newer_request_ = 0;
    newer_last_.clear();
    latest_request_ = 0;
    around_request_ = 0;
    reveal_.clear();
    open_failure_.clear();
    message_view_->clear_messages();
    set_message_status({ });
}

void ChannelTab::request_older()
{
    const ChannelMessagesPtr& shown = message_view_->messages()->messages();

    if (older_request_ != 0 || open_channel_.isEmpty() || !shown || !shown->has_older) {
        return;
    }

    older_first_ = shown->messages.empty() ? QString { } : QString::fromStdString(shown->messages.front().id);
    older_request_ = bridge_.load_older_messages(open_origin_, open_channel_);
}

void ChannelTab::request_newer()
{
    const ChannelMessagesPtr& shown = message_view_->messages()->messages();

    if (newer_request_ != 0 || latest_request_ != 0 || open_channel_.isEmpty() || !shown || !shown->has_newer) {
        return;
    }

    newer_last_ = shown->messages.empty() ? QString { } : QString::fromStdString(shown->messages.back().id);
    newer_request_ = bridge_.load_newer_messages(open_origin_, open_channel_);
}

void ChannelTab::request_latest()
{
    const ChannelMessagesPtr& shown = message_view_->messages()->messages();

    if (latest_request_ != 0 || open_channel_.isEmpty() || !shown || !shown->has_newer) {
        return;
    }

    latest_request_ = channels_.reload(open_origin_, open_channel_);
}

void ChannelTab::messages_changed(const ChannelMessagesPtr& messages)
{
    if (!messages || QString::fromStdString(messages->origin) != open_origin_ || QString::fromStdString(messages->channel_id) != open_channel_) {
        return;
    }

    // The older page is in once the first message changed: live events can come before it.
    QString first = messages->messages.empty() ? QString { } : QString::fromStdString(messages->messages.front().id);

    if (older_request_ != 0 && (first != older_first_ || !messages->has_older)) {
        older_request_ = 0;
    }

    QString last = messages->messages.empty() ? QString { } : QString::fromStdString(messages->messages.back().id);

    if (newer_request_ != 0 && (last != newer_last_ || !messages->has_newer)) {
        newer_request_ = 0;
    }

    if (!messages->has_newer) {
        latest_request_ = 0;
    }

    open_failure_.clear();

    // The message asked for is shown once a page has it.
    QString reveal;

    if (!reveal_.isEmpty() && std::ranges::any_of(messages->messages, [&](const core::Message& message) {
            return QStringLiteral("m:") + QString::fromStdString(message.id) == reveal_;
        })) {
        reveal = std::exchange(reveal_, QString { });
        around_request_ = 0;
    }

    // Shown before the rows go in, so they are laid out at the view's real size.
    message_stack_->setCurrentWidget(message_view_);
    message_view_->set_messages(messages, reveal);
    update_notice();

    set_message_status(messages->cached ? tr("Showing saved messages while the guild answers…") : QString { });
}

void ChannelTab::messages_failed(quint64 request, const QString& origin, const QString& channel_id, const QString& message)
{
    if (origin != open_origin_ || channel_id != open_channel_) {
        return;
    }

    if (request != 0 && request == older_request_) {
        older_request_ = 0;
        set_message_status(tr("Could not load older messages: %1").arg(message));
        return;
    }

    if (request != 0 && request == newer_request_) {
        newer_request_ = 0;
        set_message_status(tr("Could not load newer messages: %1").arg(message));
        return;
    }

    if (request != 0 && request == latest_request_) {
        latest_request_ = 0;
    }

    if (request != 0 && request == around_request_) {
        around_request_ = 0;
        reveal_.clear();
        set_message_status(tr("Could not load the message: %1").arg(message));
        return;
    }

    if (message_view_->messages()->messages()) {
        set_message_status(tr("Could not load new messages: %1").arg(message));
    } else {
        open_failure_ = message;
        update_notice();
    }
}

void ChannelTab::set_message_status(const QString& text)
{
    message_status_->setText(text);
    message_status_->setVisible(!text.isEmpty());
}

void ChannelTab::show_message_menu(QPoint position)
{
    QModelIndex index = message_view_->indexAt(position);

    if (!index.isValid()) {
        return;
    }

    const MessageRow row = message_view_->messages()->row(index.row());

    if (row.kind != MessageRow::Kind::MESSAGE && row.kind != MessageRow::Kind::PENDING && row.kind != MessageRow::Kind::PIN) {
        return;
    }

    // Right-clicking outside the selection selects the clicked row.
    if (!message_view_->selectionModel()->isSelected(index)) {
        message_view_->selectionModel()->select(index, QItemSelectionModel::ClearAndSelect);
        message_view_->setCurrentIndex(index);
    }

    QMenu menu { this };

    if (message_view_->has_text_selection()) {
        menu.addAction(tr("&Copy"), QKeySequence::Copy, this, [this] { QGuiApplication::clipboard()->setText(message_view_->selected_text()); });
    }

    if (!row.deleted) {
        if (QString link = message_view_->link_at(position); !link.isEmpty()) {
            menu.addAction(tr("Copy &Link"), this, [link] { QGuiApplication::clipboard()->setText(link); });
        }

        menu.addAction(tr("Copy &Text"), this, [row] { QGuiApplication::clipboard()->setText(MessageView::plain_text(row)); });

        for (const AttachmentRow& attachment : row.attachments) {
            if (!attachment.id.isEmpty()) {
                menu.addAction(tr("&Save “%1”…").arg(attachment.filename), this, [this, attachment] {
                    save_attachment(attachment.id, attachment.filename);
                });
            }
        }
    }

    if (row.kind == MessageRow::Kind::PENDING) {
        menu.addSeparator();

        if (row.failed) {
            menu.addAction(tr("&Retry Sending"), this, [this, id = row.id] { bridge_.retry_message(id); });
            menu.addAction(tr("&Discard"), this, [this, id = row.id] { bridge_.discard_message(id); });
        } else {
            menu.addAction(tr("&Cancel Sending"), this, [this, id = row.id] { bridge_.discard_message(id); });
        }
    }

    const core::Channel* channel = find_channel(store_.find(open_origin_), open_channel_);
    bool can_manage = channel != nullptr && channel->permissions.manage_messages;

    auto add_delete = [&] {
        menu.addAction(tr("&Delete Message…"), this, [this, id = row.id, own = row.own] {
            QString question = own ? tr("Delete this message? Everyone will see that it was deleted.")
                                   : tr("Delete this message for everyone? Everyone will see that it was deleted.");

            QString origin = open_origin_;
            QString channel_id = open_channel_;

            if (ask(this, tr("Delete Message"), question, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
                return;
            }

            if (quint64 request = bridge_.delete_message(origin, channel_id, id); request != 0) {
                deletes_.insert(request);
            }
        });
    };

    // A pin entry: where it points, and removing it.
    if (row.kind == MessageRow::Kind::PIN) {
        if (row.reply && !row.reply->cursor.isEmpty()) {
            menu.addAction(feather_icon(QStringLiteral("pin"), 16, palette().color(QPalette::PlaceholderText), devicePixelRatioF()),
                tr("&Jump to Pinned Message"), this, [this, line = *row.reply] { show_message(open_origin_, open_channel_, line.id, line.cursor); });
        }

        menu.addAction(tr("See All &Pinned Messages"), this, &ChannelTab::pins_requested);
        menu.addSeparator();
        menu.addAction(tr("Copy Message &ID"), this, [id = row.id] { QGuiApplication::clipboard()->setText(id); });

        if (row.own || can_manage) {
            add_delete();
        }
    }

    if (row.kind == MessageRow::Kind::MESSAGE) {
        menu.addSeparator();

        if (!row.author_id.isEmpty()) {
            menu.addAction(tr("View &Profile"), this, [this, id = row.author_id] { emit author_opened(origin_, id); });
        }

        menu.addAction(tr("Copy Message &ID"), this, [id = row.id] { QGuiApplication::clipboard()->setText(id); });

        if (!row.deleted && composer_->isVisible()) {
            QAction* reply = menu.addAction(tr("&Reply"), this, [this, id = row.id] { reply_to(id); });
            reply->setEnabled(!composer_->editing());
        }

        if (!row.deleted && channel != nullptr && channel->permissions.send_messages && channel->permissions.read_history) {
            QPoint corner = message_view_->viewport()->mapToGlobal(position);
            menu.addAction(tr("Add Re&action…"), this, [this, id = row.id, corner] { choose_reaction(id, corner); });
        }

        if (row.own && !row.deleted && composer_->isVisible()) {
            menu.addAction(tr("&Edit Message"), this, [this, id = row.id] { start_edit(id); });
        }

        if (!row.deleted && can_manage && channel->permissions.read_history) {
            QColor muted = palette().color(QPalette::PlaceholderText);

            if (row.pinned) {
                menu.addAction(feather_icon(QStringLiteral("pin-off"), 16, muted, devicePixelRatioF()), tr("U&npin Message"), this,
                    [this, id = row.id] { pin(id, false); });
            } else {
                menu.addAction(feather_icon(QStringLiteral("pin"), 16, muted, devicePixelRatioF()), tr("&Pin Message"), this,
                    [this, id = row.id] { pin(id, true); });
            }
        }

        if (!row.deleted && (row.own || can_manage)) {
            add_delete();
        }
    }

    menu.exec(message_view_->viewport()->mapToGlobal(position));
}

void ChannelTab::react(const QString& message_id, const QString& emoji, bool add)
{
    if (quint64 request = bridge_.react(open_origin_, open_channel_, message_id, emoji, add); request != 0) {
        reactions_.insert(request);
    }
}

void ChannelTab::pin(const QString& message_id, bool pin)
{
    if (quint64 request = bridge_.pin_message(open_origin_, open_channel_, message_id, pin); request != 0) {
        pins_.insert(request, pin);
    }
}

void ChannelTab::choose_reaction(const QString& message_id, QPoint global)
{
    if (reaction_picker_ == nullptr) {
        reaction_picker_ = new EmojiPicker { this };

        // Choosing an emoji the user already reacted with takes the reaction back, as clicking its chip does.
        connect(reaction_picker_, &EmojiPicker::chosen, this, [this](const QString& text, bool) {
            int index = message_view_->messages()->find(QStringLiteral("m:") + reacting_to_);

            if (index < 0) {
                return;
            }

            const auto& reactions = message_view_->messages()->row(index).reactions;
            auto chip = std::ranges::find(reactions, text, &ReactionChip::emoji);
            react(reacting_to_, text, chip == reactions.end() || !chip->me);
        });
    }

    reacting_to_ = message_id;
    reaction_picker_->open_at(global);
}

void ChannelTab::dragEnterEvent(QDragEnterEvent* event)
{
    if (!composer_->isVisible() || composer_->editing() || Composer::dropped_files(event->mimeData()).isEmpty()) {
        event->ignore();
        return;
    }

    event->acceptProposedAction();
    composer_->set_dropping(true);
}

void ChannelTab::dragMoveEvent(QDragMoveEvent* event)
{
    event->acceptProposedAction();
}

void ChannelTab::dragLeaveEvent(QDragLeaveEvent* event)
{
    composer_->set_dropping(false);
    event->accept();
}

void ChannelTab::dropEvent(QDropEvent* event)
{
    composer_->set_dropping(false);
    composer_->add_files(Composer::dropped_files(event->mimeData()));
    composer_->setFocus();
    event->acceptProposedAction();
}

void ChannelTab::save_attachment(const QString& attachment_id, const QString& filename)
{
    if (quint64 request = bridge_.fetch_attachment(open_origin_, attachment_id); request != 0) {
        downloads_.insert(request, filename);
        emit status_message(tr("Downloading %1…").arg(filename));
    }
}

void ChannelTab::save_file(const QString& file, const QString& filename)
{
    // The tab may close while the dialog is open.
    QPointer self { this };
    QString notice = ui::save_attachment(this, file, filename).notice();

    if (self && !notice.isEmpty()) {
        emit status_message(notice);
    }
}

void ChannelTab::view_picture(const ViewedPicture& picture)
{
    delete viewer_;

    viewer_ = new ImageViewer { previews_, open_origin_, picture, window() };
    connect(viewer_, &ImageViewer::notice, this, &ChannelTab::status_message);
    viewer_->open();
}

void ChannelTab::save_draft()
{
    draft_timer_->stop();

    if (!channel_id_.isEmpty()) {
        drafts_.save(origin_, channel_id_, composer_->draft(), composer_->files());
    }
}

void ChannelTab::load_draft()
{
    composer_->set_draft(channel_id_.isEmpty() ? QString { } : drafts_.text(origin_, channel_id_));
    composer_->clear_files();
    composer_->add_files(drafts_.files(origin_, channel_id_));
}

void ChannelTab::send(const QString& content, const QStringList& files, const QString& reply_to)
{
    if (origin_.isEmpty() || channel_id_.isEmpty()) {
        return;
    }

    quint64 request = bridge_.send_message(origin_, channel_id_, content, files, reply_to);

    if (request == 0) {
        emit status_message(tr("Binguschat is busy. Try again."));
        return;
    }

    sends_.insert(request);
    message_view_->scroll_to_bottom();
}

void ChannelTab::edit(const QString& message_id, const QString& content, int revision)
{
    if (open_channel_.isEmpty()) {
        return;
    }

    if (quint64 request = bridge_.edit_message(open_origin_, open_channel_, message_id, content, revision); request != 0) {
        edits_.insert(request);
    } else {
        emit status_message(tr("Binguschat is busy. Try again."));
    }
}

void ChannelTab::start_edit(const QString& message_id)
{
    const ChannelMessagesPtr& shown = message_view_->messages()->messages();

    if (!shown) {
        return;
    }

    auto found = std::ranges::find(shown->messages, message_id.toStdString(), &core::Message::id);

    if (found == shown->messages.end() || found->deleted) {
        return;
    }

    composer_->start_edit(message_id, QString::fromStdString(found->content.value_or("")), found->revision);

    if (int row = message_view_->messages()->find(QStringLiteral("m:") + message_id); row >= 0) {
        QModelIndex index = message_view_->model()->index(row, 0);
        message_view_->selectionModel()->select(index, QItemSelectionModel::ClearAndSelect);
        message_view_->scrollTo(index);
    }
}

void ChannelTab::reply_to(const QString& message_id)
{
    int index = message_view_->messages()->find(QStringLiteral("m:") + message_id);

    if (index < 0) {
        return;
    }

    const MessageRow& row = message_view_->messages()->row(index);

    if (row.kind == MessageRow::Kind::MESSAGE && !row.deleted) {
        composer_->start_reply(message_id, row.author, row.author_color);
    }
}

void ChannelTab::edit_last()
{
    const ChannelMessagesPtr& shown = message_view_->messages()->messages();
    const GuildEntry* guild = store_.find(open_origin_);

    if (!shown || guild == nullptr || !guild->state) {
        return;
    }

    const std::string& self = guild->state->self.id;

    for (const auto& message : std::views::reverse(shown->messages)) {
        if (message.author_member_id == self && !message.deleted && !core::is_system(message)) {
            start_edit(QString::fromStdString(message.id));
            return;
        }
    }
}

void ChannelTab::update_typing()
{
    typing_->setVisible(composer_->isVisible());

    QStringList ids = typists_.value({ origin_, channel_id_ });
    const GuildEntry* guild = store_.find(origin_);
    QStringList names;

    for (const QString& id : ids) {
        QString name = tr("Someone");

        if (guild != nullptr && guild->state) {
            auto member = std::ranges::find(guild->state->members, id.toStdString(), &core::Member::id);

            if (member != guild->state->members.end()) {
                name = member_name(*member);
            }
        }

        names.push_back(QStringLiteral("<b>%1</b>").arg(name.toHtmlEscaped()));
    }

    QString text;

    if (names.size() == 1) {
        text = tr("%1 is typing…").arg(names[0]);
    } else if (names.size() == 2) {
        text = tr("%1 and %2 are typing…").arg(names[0], names[1]);
    } else if (names.size() == 3) {
        text = tr("%1, %2 and %3 are typing…").arg(names[0], names[1], names[2]);
    } else if (names.size() > 3) {
        text = tr("Several people are typing…");
    }

    typing_->setText(text);
}

} // namespace binguschat::ui
