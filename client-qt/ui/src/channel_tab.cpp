// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "channel_tab.hpp"

#include "attachment_previews.hpp"
#include "attachment_save.hpp"
#include "avatar.hpp"
#include "call_scene.hpp"
#include "compose_box.hpp"
#include "composer.hpp"
#include "context_menu.hpp"
#include "emoji_panel.hpp"
#include "guild_store.hpp"
#include "icons.hpp"
#include "image_viewer.hpp"
#include "message_model.hpp"
#include "message_view.hpp"
#include "quick.hpp"
#include "settings_common.hpp"
#include "style.hpp"
#include "video_player.hpp"

#include <QClipboard>
#include <QGuiApplication>
#include <QWindow>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>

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

} // namespace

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

void TabNotice::set(const QString& text, const QString& action_text)
{
    if (text != text_ || action_text != action_text_) {
        text_ = text;
        action_text_ = action_text;
        emit changed();
    }
}

void TabNotice::act()
{
    emit acted();
}

ChannelTab::ChannelTab(Bridge& bridge, GuildStore& store, VoiceStore& voice, OpenChannels& channels, DraftStore& drafts, AvatarStore& avatars,
    EmojiPicker& emoji, QWindow& host, ToScreen to_screen, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , store_ { store }
    , drafts_ { drafts }
    , view_ { channels.next_view() }
    , host_ { host }
    , to_screen_ { std::move(to_screen) }
    , emoji_ { emoji }
{
    notice_ = new TabNotice { this };

    message_view_ = new MessageView { to_screen_, false, this };
    avatars_ = &avatars;
    message_view_->set_avatars(&avatars);
    previews_ = new AttachmentPreviews { bridge_, this };
    message_view_->set_previews(previews_);

    scene_ = new CallScene { bridge_, store_, voice, avatars, view_, host_ };

    composer_ = new Composer { emoji_, this };
    composer_->set_paste_directory(bridge_.pasted_directory());
    composer_->set_avatars(&avatars);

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

    connect(notice_, &TabNotice::acted, this, [this] {
        if (origin_.isEmpty()) {
            emit join_requested();
        } else if (!open_failure_.isEmpty()) {
            open_failure_.clear();
            bridge_.open_channel(view_, open_origin_, open_channel_);
            update_notice();
        } else {
            bridge_.refresh_guild(origin_);
        }
    });

    connect(&bridge_, &Bridge::channel_messages_changed, this, &ChannelTab::messages_changed);
    connect(&bridge_, &Bridge::channel_messages_failed, this, &ChannelTab::messages_failed);

    connect(&bridge_, &Bridge::events_dropped, this, [this] {
        if (!open_channel_.isEmpty()) {
            bridge_.open_channel(view_, open_origin_, open_channel_);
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
    connect(message_view_, &MessageView::video_clicked, this, &ChannelTab::play_video);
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
    connect(message_view_, &MessageView::menu_requested, this, &ChannelTab::show_message_menu);

    update_composer();
    update_notice();
}

ChannelTab::~ChannelTab()
{
    save_draft();
    close_channel();
    delete scene_;
}

ComposeBox* ChannelTab::box() const
{
    return composer_->box();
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
    around_request_ = bridge_.load_messages_around(view_, origin, channel_id, cursor);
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

bool ChannelTab::showing_call() const
{
    const core::Channel* channel = find_channel(store_.find(origin_), channel_id_);
    return channel != nullptr && channel->type == "voice";
}

QString ChannelTab::title() const
{
    if (const core::Channel* channel = find_channel(store_.find(origin_), channel_id_)) {
        return (channel->type == "voice" ? QString { } : QStringLiteral("#")) + QString::fromStdString(channel->name);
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
        return QStringLiteral("%1%2 — %3").arg(channel->type == "voice" ? QString { } : QStringLiteral("#"), QString::fromStdString(channel->name), guild->name());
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

    scene_->refresh();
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
    return page_ == QStringLiteral("notice") ? notice_->text() : QString { };
}

QString ChannelTab::message_status() const
{
    return message_view_->status();
}

void ChannelTab::update_notice()
{
    const GuildEntry* guild = store_.find(origin_);
    const core::Channel* channel = find_channel(guild, channel_id_);

    if (origin_.isEmpty()) {
        bool none = store_.origins().isEmpty();
        notice_->set(none ? tr("You have not joined any guild yet.") : QString { }, none ? tr("Join a Guild…") : QString { });
    } else if (guild != nullptr && !guild->state && guild->status == GuildEntry::Status::FAILED) {
        notice_->set(tr("Could not load %1.\n%2").arg(guild->name(), guild->failure), tr("Try Again"));
    } else if (guild == nullptr || !guild->state) {
        notice_->set(guild != nullptr ? tr("Loading %1…").arg(guild->name()) : tr("Loading…"));
    } else if (guild->state->channels.empty()) {
        notice_->set(tr("There are no channels you can see in this guild."));
    } else if (channel != nullptr && !open_failure_.isEmpty()) {
        notice_->set(tr("Could not load messages.\n%1").arg(open_failure_), tr("Try Again"));
    } else if (channel != nullptr) {
        notice_->set(tr("Loading messages…"));
    } else {
        notice_->set(tr("Choose a channel."));
    }

    bool call = showing_call();
    scene_->show_channel(call ? origin_ : QString { }, call ? channel_id_ : QString { });

    bool loaded = channel != nullptr && message_view_->messages()->messages() != nullptr;
    set_page(call ? QStringLiteral("call") : loaded ? QStringLiteral("messages") : QStringLiteral("notice"));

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

    if (bool composing = find_channel(guild, channel_id_) != nullptr && !showing_call(); composing != composing_) {
        composing_ = composing;

        if (!composing_) {
            composer_->box()->hide_completions();
        }

        emit page_changed();
    }
    update_typing();
}

void ChannelTab::open_channel()
{
    close_channel();

    // Only channels the guild has: a restored tab waits for the guild's state. Voice channels have no
    // messages.
    if (find_channel(store_.find(origin_), channel_id_) == nullptr || showing_call()) {
        return;
    }

    open_origin_ = origin_;
    open_channel_ = channel_id_;

    if (const GuildEntry* guild = store_.find(origin_); guild != nullptr && guild->state) {
        message_view_->set_guild(guild->state);
    }

    if (bridge_.open_channel(view_, origin_, channel_id_) == 0) {
        open_failure_ = tr("Binguschat is busy. Try again.");
    }
}

void ChannelTab::close_channel()
{
    if (!open_channel_.isEmpty()) {
        bridge_.close_channel(view_, open_origin_, open_channel_);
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
    close_video();
    message_view_->clear_messages();
    set_message_status({ });
}

void ChannelTab::request_older()
{
    const ChannelMessagesPtr& shown = message_view_->messages()->messages();

    if (older_request_ != 0 || open_channel_.isEmpty() || !shown || !shown->has_older) {
        return;
    }

    older_first_ = shown->messages.empty() ? QString { } : QString::fromStdString(shown->messages.front()->id);
    older_request_ = bridge_.load_older_messages(view_, open_origin_, open_channel_);
}

void ChannelTab::request_newer()
{
    const ChannelMessagesPtr& shown = message_view_->messages()->messages();

    if (newer_request_ != 0 || latest_request_ != 0 || open_channel_.isEmpty() || !shown || !shown->has_newer) {
        return;
    }

    newer_last_ = shown->messages.empty() ? QString { } : QString::fromStdString(shown->messages.back()->id);
    newer_request_ = bridge_.load_newer_messages(view_, open_origin_, open_channel_);
}

void ChannelTab::request_latest()
{
    const ChannelMessagesPtr& shown = message_view_->messages()->messages();

    if (latest_request_ != 0 || open_channel_.isEmpty() || !shown || !shown->has_newer) {
        return;
    }

    latest_request_ = bridge_.open_channel(view_, open_origin_, open_channel_);
}

void ChannelTab::messages_changed(const ChannelMessagesPtr& messages)
{
    if (!messages || messages->view != view_ || QString::fromStdString(messages->origin) != open_origin_
        || QString::fromStdString(messages->channel_id) != open_channel_) {
        return;
    }

    // The older page is in once the first message changed: live events can come before it.
    QString first = messages->messages.empty() ? QString { } : QString::fromStdString(messages->messages.front()->id);

    if (older_request_ != 0 && (first != older_first_ || !messages->has_older)) {
        older_request_ = 0;
    }

    QString last = messages->messages.empty() ? QString { } : QString::fromStdString(messages->messages.back()->id);

    if (newer_request_ != 0 && (last != newer_last_ || !messages->has_newer)) {
        newer_request_ = 0;
    }

    if (!messages->has_newer) {
        latest_request_ = 0;
    }

    open_failure_.clear();

    // The message asked for is shown once a page has it.
    QString reveal;

    if (!reveal_.isEmpty() && std::ranges::any_of(messages->messages, [&](const auto& message) {
            return QStringLiteral("m:") + QString::fromStdString(message->id) == reveal_;
        })) {
        reveal = std::exchange(reveal_, QString { });
        around_request_ = 0;
    }

    // Shown before the rows go in, so they are laid out at the view's real size.
    set_page(QStringLiteral("messages"));
    message_view_->set_messages(messages, reveal);
    update_notice();

    set_message_status(messages->cached ? tr("Showing saved messages while the guild answers…") : QString { });
}

void ChannelTab::messages_failed(quint64 request, quint64 view, const QString& origin, const QString& channel_id, const QString& message)
{
    if (view != view_ || origin != open_origin_ || channel_id != open_channel_) {
        return;
    }

    if (request != 0 && request == older_request_) {
        older_request_ = 0;
        set_message_status(tr("Could not load older messages: %1").arg(message), true);
        return;
    }

    if (request != 0 && request == newer_request_) {
        newer_request_ = 0;
        set_message_status(tr("Could not load newer messages: %1").arg(message), true);
        return;
    }

    if (request != 0 && request == latest_request_) {
        latest_request_ = 0;
    }

    if (request != 0 && request == around_request_) {
        around_request_ = 0;
        reveal_.clear();
        set_message_status(tr("Could not load the message: %1").arg(message), true);
        return;
    }

    if (message_view_->messages()->messages()) {
        set_message_status(tr("Could not load new messages: %1").arg(message), true);
    } else {
        open_failure_ = message;
        update_notice();
    }
}

void ChannelTab::set_message_status(const QString& text, bool failed)
{
    message_view_->set_status(text, failed);
}

void ChannelTab::show_message_menu(const QString& key, const QString& link, QPoint global)
{
    int index = message_view_->messages()->find(key);

    if (index < 0) {
        return;
    }

    const MessageRow row = message_view_->messages()->row(index);

    if (row.kind != MessageRow::Kind::MESSAGE && row.kind != MessageRow::Kind::PENDING && row.kind != MessageRow::Kind::PIN) {
        return;
    }

    auto* menu = new ContextMenu { this };

    if (message_view_->has_text_selection()) {
        menu->add(tr("&Copy"), [this] { QGuiApplication::clipboard()->setText(message_view_->selected_text()); },
            { .keys = QKeySequence { QKeySequence::Copy }.toString(QKeySequence::NativeText) });
    }

    if (!row.deleted) {
        if (!link.isEmpty()) {
            menu->add(tr("Copy &Link"), [link] { QGuiApplication::clipboard()->setText(link); });
        }

        menu->add(tr("Copy &Text"), [row] { QGuiApplication::clipboard()->setText(MessageView::plain_text(row)); });

        for (const AttachmentRow& attachment : row.attachments) {
            if (!attachment.id.isEmpty()) {
                menu->add(tr("&Save “%1”…").arg(attachment.filename), [this, attachment] {
                    save_attachment(attachment.id, attachment.filename);
                });
            }
        }
    }

    if (row.kind == MessageRow::Kind::PENDING) {
        menu->add_separator();

        if (row.failed) {
            menu->add(tr("&Retry Sending"), [this, id = row.id] { bridge_.retry_message(id); });
            menu->add(tr("&Discard"), [this, id = row.id] { bridge_.discard_message(id); });
        } else {
            menu->add(tr("&Cancel Sending"), [this, id = row.id] { bridge_.discard_message(id); });
        }
    }

    const core::Channel* channel = find_channel(store_.find(open_origin_), open_channel_);
    bool can_manage = channel != nullptr && channel->permissions.manage_messages;

    auto add_delete = [&] {
        menu->add(tr("&Delete Message…"), [this, id = row.id, own = row.own] {
            QString question = own ? tr("Delete this message? Everyone will see that it was deleted.")
                                   : tr("Delete this message for everyone? Everyone will see that it was deleted.");

            QString origin = open_origin_;
            QString channel_id = open_channel_;

            Question::ask(this, tr("Delete Message"), question, tr("Delete"), true, [this, origin, channel_id, id] {
                if (quint64 request = bridge_.delete_message(origin, channel_id, id); request != 0) {
                    deletes_.insert(request);
                }
            });
        });
    };

    if (row.kind == MessageRow::Kind::PIN) {
        if (row.reply && !row.reply->cursor.isEmpty()) {
            menu->add(
                tr("&Jump to Pinned Message"), [this, line = *row.reply] { show_message(open_origin_, open_channel_, line.id, line.cursor); },
                { .icon = QStringLiteral("pin") });
        }

        menu->add(tr("See All &Pinned Messages"), [this] { emit pins_requested(); });
        menu->add_separator();
        menu->add(tr("Copy Message &ID"), [id = row.id] { QGuiApplication::clipboard()->setText(id); });

        if (row.own || can_manage) {
            add_delete();
        }
    }

    if (row.kind == MessageRow::Kind::MESSAGE) {
        menu->add_separator();

        if (!row.author_id.isEmpty()) {
            menu->add(tr("View &Profile"), [this, id = row.author_id] { emit author_opened(origin_, id); });
        }

        menu->add(tr("Copy Message &ID"), [id = row.id] { QGuiApplication::clipboard()->setText(id); });

        if (!row.deleted && composing_) {
            menu->add(tr("&Reply"), [this, id = row.id] { reply_to(id); }, { .enabled = !composer_->editing() });
        }

        if (!row.deleted && channel != nullptr && channel->permissions.send_messages && channel->permissions.read_history) {
            menu->add(tr("Add Re&action…"), [this, id = row.id, global] { choose_reaction(id, host_.mapFromGlobal(QPointF { global })); });
        }

        if (row.own && !row.deleted && composing_) {
            menu->add(tr("&Edit Message"), [this, id = row.id] { start_edit(id); });
        }

        if (!row.deleted && can_manage && channel->permissions.read_history) {
            if (row.pinned) {
                menu->add(tr("U&npin Message"), [this, id = row.id] { pin(id, false); }, { .icon = QStringLiteral("pin-off") });
            } else {
                menu->add(tr("&Pin Message"), [this, id = row.id] { pin(id, true); }, { .icon = QStringLiteral("pin") });
            }
        }

        if (!row.deleted && (row.own || can_manage)) {
            add_delete();
        }
    }

    menu->popup(global);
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

// The emoji panel gives a custom emoji as <:name:id>; reactions know it as "custom:" and its ID.
QString ChannelTab::reaction_key(const QString& picked)
{
    static const QRegularExpression CUSTOM { QStringLiteral("^<:[A-Za-z0-9_]{2,32}:([0-9a-f-]{36})>$") };

    QRegularExpressionMatch match = CUSTOM.match(picked);
    return match.hasMatch() ? QString { CUSTOM_REACTION_PREFIX } + match.captured(1) : picked;
}

void ChannelTab::choose_reaction(const QString& message_id, QPointF point)
{
    // Choosing an emoji the user already reacted with takes the reaction back, as clicking its chip does.
    const GuildEntry* guild = store_.find(open_origin_);

    emoji_.open(point, false, this, CustomEmojis::of(guild != nullptr ? guild->state : GuildStatePtr { }, avatars_), [this, message_id](const QString& picked, bool) {
        QString text = reaction_key(picked);
        int index = message_view_->messages()->find(QStringLiteral("m:") + message_id);

        if (index < 0) {
            return;
        }

        const auto& reactions = message_view_->messages()->row(index).reactions;
        auto chip = std::ranges::find(reactions, text, &ReactionChip::emoji);
        react(message_id, text, chip == reactions.end() || !chip->me);
    });
}

bool ChannelTab::drag_entered(const QList<QUrl>& urls)
{
    if (!composing_ || composer_->editing() || ComposeBox::local_files(urls).isEmpty()) {
        return false;
    }

    composer_->set_dropping(true);
    return true;
}

void ChannelTab::drag_left()
{
    composer_->set_dropping(false);
}

void ChannelTab::dropped(const QList<QUrl>& urls)
{
    composer_->set_dropping(false);
    composer_->add_files(ComposeBox::local_files(urls));
    composer_->focus_editor();
}

void ChannelTab::set_page(const QString& page)
{
    if (page != page_) {
        page_ = page;
        emit page_changed();
    }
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
    ui::save_attachment(this, file, filename, [this](const SaveResult& result) { emit status_message(result.notice()); });
}

void ChannelTab::view_picture(const ViewedPicture& picture)
{
    delete picture_;
    picture_ = new PictureView { previews_, open_origin_, picture, this };

    connect(picture_, &PictureView::save_requested, this, [this, view = picture_.data()] {
        ui::save_attachment(view, view->file(), view->filename(), [this, view](const SaveResult& result) {
            view->show_toast(result.notice());
            emit status_message(result.notice());
        });
    });

    connect(picture_, &PictureView::close_requested, this, [this, view = picture_.data()] {
        view->deleteLater();
        picture_ = nullptr;
        emit picture_changed();
    });

    emit picture_changed();
}

void ChannelTab::play_video(const QString& attachment_id, const QString& filename)
{
    if (video_ != nullptr && video_->attachment_id() == attachment_id) {
        video_->toggle();
        return;
    }

    close_video();
    video_ = new VideoPlayer { *previews_, open_origin_, attachment_id, filename, this };

    connect(video_, &VideoPlayer::save_requested, this, [this, video = video_.data()] { save_file(video->file(), video->filename()); });

    connect(video_, &VideoPlayer::full_screen_requested, this, [this, video = video_.data()](bool full_screen) {
        if (full_screen) {
            VideoWindow::show_video(*video, host_);
        }
    });

    message_view_->set_video(video_);
}

void ChannelTab::close_video()
{
    if (video_ != nullptr) {
        video_->leave_full_screen();
        message_view_->set_video(nullptr);
        video_->deleteLater();
        video_ = nullptr;
    }
}

PictureView* ChannelTab::picture() const
{
    return picture_;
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

    std::string id = message_id.toStdString();
    auto found = std::ranges::find_if(shown->messages, [&](const auto& message) { return message->id == id; });

    if (found == shown->messages.end() || (*found)->deleted) {
        return;
    }

    composer_->start_edit(message_id, QString::fromStdString((*found)->content.value_or("")), (*found)->revision);

    message_view_->select(QStringLiteral("m:") + message_id);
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
        if (message->author_member_id == self && !message->deleted && !core::is_system(*message)) {
            start_edit(QString::fromStdString(message->id));
            return;
        }
    }
}

void ChannelTab::update_typing()
{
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

    composer_->set_typing(text);
}

} // namespace binguschat::ui
