// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "message_model.hpp"

#include <QFileInfo>
#include <QImageReader>
#include <QLocale>

#include <algorithm>
#include <span>
#include <ranges>

namespace binguschat::ui {

namespace {

    // Messages from one author closer together than this share a group.
    constexpr qint64 GROUP_GAP_SECONDS = 7 * 60;

    QDateTime local_time(core::WallTime time)
    {
        return QDateTime::fromMSecsSinceEpoch(time.time_since_epoch().count()).toLocalTime();
    }

    QString author_name(const core::GuildState* state, const std::string& id)
    {
        const core::Member* member = find_member(state, id);
        return member ? member_name(*member) : MessageModel::tr("Unknown member");
    }

    markdown::Document parse_content(const core::GuildState* state, const QString& content)
    {
        return markdown::parse(content, [state](const QString& id) { return QStringLiteral("@") + author_name(state, id.toStdString()); });
    }

    void render_text(const core::GuildState* state, const QString& content, MessageRow& row)
    {
        row.document = parse_content(state, content);
        row.text = markdown::plain_text(row.document);
    }

    void set_author(const core::GuildState* state, const std::string& id, MessageRow& row)
    {
        row.author_id = QString::fromStdString(id);
        row.author = author_name(state, id);
        row.author_color = role_color(state, find_member(state, id));
        row.own = state != nullptr && state->self.id == id;

        if (const core::Member* member = find_member(state, id); member != nullptr && member->avatar) {
            row.author_issuer = QString::fromStdString(member->issuer);
            row.author_avatar = QString::fromStdString(*member->avatar);
        }
    }

    // The answered message as loaded, which is newer than the guild's preview; else the preview.
    ReplyLine reply_line(const core::GuildState* state, const core::ChannelMessages& channel, const std::string& id,
        const std::optional<core::ReplyPreview>& preview)
    {
        ReplyLine line;
        line.id = QString::fromStdString(id);

        auto loaded = std::ranges::find(channel.messages, id, &core::Message::id);
        std::string author_id;
        std::optional<std::string> content;
        bool deleted = false;
        bool attachments = false;

        if (loaded != channel.messages.end()) {
            line.cursor = QString::fromStdString(loaded->cursor);
            author_id = loaded->author_member_id;
            content = loaded->content;
            deleted = loaded->deleted;
            attachments = !loaded->attachments.empty();
        } else if (preview) {
            line.cursor = QString::fromStdString(preview->cursor);
            author_id = preview->author_member_id;
            content = preview->excerpt;
            deleted = preview->deleted;
            attachments = !content;
        } else {
            line.notice = MessageModel::tr("Original message could not be loaded");
            return line;
        }

        if (deleted) {
            line.notice = MessageModel::tr("Original message was deleted");
            return line;
        }

        line.author = QStringLiteral("@") + author_name(state, author_id);
        line.author_color = role_color(state, find_member(state, author_id));

        if (content && !content->empty()) {
            line.text = readable_text(state, QString::fromStdString(*content)).simplified();
        }

        if (line.text.isEmpty() && attachments) {
            line.text = MessageModel::tr("Click to see attachment");
        }

        return line;
    }

    // Pictures larger than this stay files to open, so a channel never downloads them unasked.
    constexpr qint64 MAX_PREVIEW_BYTES = 16 * 1024 * 1024;

    bool previewable(const std::string& content_type)
    {
        return content_type == "image/png" || content_type == "image/jpeg" || content_type == "image/gif" || content_type == "image/webp";
    }

    AttachmentRow attachment_row(const core::Attachment& attachment)
    {
        AttachmentRow row { QString::fromStdString(attachment.id), QString::fromStdString(attachment.filename), attachment.size, { }, { } };

        if (previewable(attachment.content_type) && attachment.width.value_or(0) > 0 && attachment.height.value_or(0) > 0
            && attachment.size <= MAX_PREVIEW_BYTES) {
            row.image = QSize { *attachment.width, *attachment.height };
        }

        return row;
    }

    // An unsent file is shown from where it is, when it is a picture.
    AttachmentRow pending_row(const core::PendingAttachment& attachment)
    {
        QString path = QString::fromStdU16String(attachment.path.u16string());
        AttachmentRow row { QString::fromStdString(attachment.attachment_id.value_or("")), QString::fromStdString(attachment.filename), 0, { }, { } };

        if (QFileInfo info { path }; info.size() > MAX_PREVIEW_BYTES) {
            return row;
        }

        QImageReader reader { path };

        if (QSize size = reader.size(); reader.canRead() && size.isValid() && !size.isEmpty()) {
            row.image = size;
            row.local_file = path;
        }

        return row;
    }

} // namespace

const core::Member* find_member(const core::GuildState* state, const std::string& id)
{
    if (state == nullptr) {
        return nullptr;
    }

    if (state->self.id == id) {
        return &state->self;
    }

    auto found = std::ranges::find(state->members, id, &core::Member::id);
    return found == state->members.end() ? nullptr : &*found;
}

QColor role_color(const core::GuildState* state, const core::Member* member)
{
    if (state == nullptr || member == nullptr) {
        return { };
    }

    for (const auto& role : state->roles) {
        if (!role.is_everyone && role.color != 0 && std::ranges::contains(member->role_ids, role.id)) {
            return QColor::fromRgb(static_cast<QRgb>(role.color));
        }
    }

    return { };
}

QString member_name(const core::Member& member)
{
    if (member.display_name && !member.display_name->empty()) {
        return QString::fromStdString(*member.display_name);
    }

    if (member.username && !member.username->empty()) {
        return QString::fromStdString(*member.username);
    }

    return QString::fromStdString(member.subject);
}

QString readable_text(const core::GuildState* state, const QString& content)
{
    return markdown::plain_text(parse_content(state, content));
}

bool MessageRow::same_as(const MessageRow& other) const
{
    MessageRow copy = *this;
    copy.version = other.version;
    return copy == other;
}

MessageModel::MessageModel(QObject* parent)
    : QAbstractListModel { parent }
{
}

void MessageModel::set_guild(const GuildStatePtr& state)
{
    guild_ = state;
    rebuild();
}

void MessageModel::set_messages(const ChannelMessagesPtr& messages)
{
    messages_ = messages;
    rebuild();
}

void MessageModel::clear()
{
    beginResetModel();
    messages_.reset();
    rows_.clear();
    parsed_.clear();
    endResetModel();
}

const ChannelMessagesPtr& MessageModel::messages() const noexcept
{
    return messages_;
}

const GuildStatePtr& MessageModel::guild() const noexcept
{
    return guild_;
}

const MessageRow& MessageModel::row(int index) const
{
    return rows_.at(static_cast<std::size_t>(index));
}

int MessageModel::find(const QString& key) const
{
    auto found = std::ranges::find(rows_, key, &MessageRow::key);
    return found == rows_.end() ? -1 : static_cast<int>(found - rows_.begin());
}

int MessageModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

QVariant MessageModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return { };
    }

    const MessageRow& row = rows_[static_cast<std::size_t>(index.row())];

    switch (role) {
    case Qt::DisplayRole:
        return row.text;
    case Qt::ToolTipRole: {
        if (row.kind != MessageRow::Kind::MESSAGE && row.kind != MessageRow::Kind::PENDING && row.kind != MessageRow::Kind::PIN) {
            return { };
        }

        QLocale locale;
        QString tip = locale.toString(row.at, QLocale::LongFormat);

        if (row.edited_at.isValid()) {
            tip += QStringLiteral("\n") + tr("Edited %1").arg(locale.toString(row.edited_at, QLocale::LongFormat));
        }

        return tip;
    }
    case KEY:
        return row.key;
    case KIND:
        return static_cast<int>(row.kind);
    default:
        return { };
    }
}

std::vector<MessageRow> MessageModel::build()
{
    std::vector<MessageRow> rows;

    if (!messages_) {
        return rows;
    }

    const core::GuildState* state = guild_.get();

    // The top: older history to load, or the beginning of the channel.
    MessageRow top;
    top.kind = messages_->has_older ? MessageRow::Kind::OLDER : MessageRow::Kind::START;
    top.key = messages_->has_older ? QStringLiteral("older") : QStringLiteral("start");

    if (state != nullptr) {
        auto channel = std::ranges::find(state->channels, messages_->channel_id, &core::Channel::id);

        if (channel != state->channels.end() && !messages_->has_older) {
            top.text = QString::fromStdString(channel->name);
        }
    }

    rows.push_back(std::move(top));

    std::string self_id = state ? state->self.id : std::string { };

    // Parsing every message's markdown again on each change is what an update would cost otherwise.
    QHash<QString, Parsed> parsed;

    for (const auto& message : messages_->messages) {
        // System entries this client does not know, and deleted ones, are not shown.
        bool pin = message.kind == core::MESSAGE_KIND_PIN;

        if (core::is_system(message) && (!pin || message.deleted)) {
            continue;
        }

        MessageRow row;
        row.kind = pin ? MessageRow::Kind::PIN : MessageRow::Kind::MESSAGE;
        row.key = QStringLiteral("m:") + QString::fromStdString(message.id);
        row.id = QString::fromStdString(message.id);
        row.at = local_time(message.created_at);
        row.deleted = message.deleted;
        set_author(state, message.author_member_id, row);

        if (message.edited_at && !message.deleted) {
            row.edited_at = local_time(*message.edited_at);
        }

        if (message.content && !message.deleted) {
            auto cached = parsed_.find(row.id);

            if (cached == parsed_.end() || cached->revision != message.revision || cached->state != state) {
                render_text(state, QString::fromStdString(*message.content), row);
                parsed.insert(row.id, Parsed { message.revision, state, row.document, row.text });
            } else {
                row.document = cached->document;
                row.text = cached->text;
                parsed.insert(row.id, std::move(cached.value()));
            }
        }

        if (row.edited_at.isValid()) {
            markdown::mark_edited(row.document, tr(" (edited)"));
        }

        for (const auto& attachment : message.attachments) {
            row.attachments.push_back(attachment_row(attachment));
        }

        if (message.reply_to && !message.deleted) {
            row.reply = reply_line(state, *messages_, message.reply_to->id, message.reply_to);
        }

        if (pin) {
            rows.push_back(std::move(row));
            continue;
        }

        row.pinned = message.pinned;

        if (!message.deleted) {
            for (const auto& reaction : message.reactions) {
                row.reactions.push_back({ QString::fromStdString(reaction.emoji), reaction.count, reaction.me });
            }
        }

        row.mentions_me = !self_id.empty() && std::ranges::contains(message.mentions, self_id);
        rows.push_back(std::move(row));
    }

    if (messages_->has_newer) {
        MessageRow bottom;
        bottom.kind = MessageRow::Kind::NEWER;
        bottom.key = QStringLiteral("newer");
        rows.push_back(std::move(bottom));
    }

    for (const auto& pending : messages_->has_newer ? std::span<const core::PendingMessage> { } : std::span { messages_->pending }) {
        MessageRow row;
        row.kind = MessageRow::Kind::PENDING;
        row.key = QStringLiteral("p:") + QString::fromStdString(pending.client_message_id);
        row.id = QString::fromStdString(pending.client_message_id);
        row.at = local_time(pending.created_at);
        set_author(state, self_id, row);
        row.own = true;
        render_text(state, QString::fromStdString(pending.content), row);

        if (pending.reply_to_id) {
            row.reply = reply_line(state, *messages_, *pending.reply_to_id, std::nullopt);
        }

        for (const auto& attachment : pending.attachments) {
            row.attachments.push_back(pending_row(attachment));
        }

        if (pending.state == core::PendingState::FAILED) {
            row.failed = true;
            row.failure = pending.failure_message.empty() ? QString::fromStdString(pending.failure_code) : QString::fromStdString(pending.failure_message);
        } else if (pending.attempts > 0) {
            row.failure = tr("Trying again…");
        }

        rows.push_back(std::move(row));
    }

    // Groups: name and avatar again after another author, a pause, or a new day.
    const MessageRow* previous = nullptr;

    for (auto& row : rows) {
        if (row.kind != MessageRow::Kind::MESSAGE && row.kind != MessageRow::Kind::PENDING && row.kind != MessageRow::Kind::PIN) {
            previous = nullptr;
            continue;
        }

        // Entries stand alone: they start a group, and the message after one starts another.
        row.day_start = previous == nullptr || previous->at.date() != row.at.date();
        row.group_start = row.day_start || row.reply || row.kind == MessageRow::Kind::PIN || previous->kind == MessageRow::Kind::PIN
            || previous->author_id != row.author_id || previous->at.secsTo(row.at) > GROUP_GAP_SECONDS || previous->at > row.at;
        previous = &row;
    }

    parsed_ = std::move(parsed);
    return rows;
}

void MessageModel::rebuild()
{
    std::vector<MessageRow> fresh = build();

    // Rows that stay are those before and after the part that changed, matched by key.
    std::size_t prefix = 0;

    while (prefix < rows_.size() && prefix < fresh.size() && rows_[prefix].key == fresh[prefix].key) {
        ++prefix;
    }

    std::size_t suffix = 0;

    while (suffix < rows_.size() - prefix && suffix < fresh.size() - prefix
        && rows_[rows_.size() - 1 - suffix].key == fresh[fresh.size() - 1 - suffix].key) {
        ++suffix;
    }

    // Kept rows keep their version unless what they show changed; new rows get a new one.
    auto version = [&](std::size_t fresh_index, std::size_t old_index) {
        const MessageRow& old = rows_[old_index];
        fresh[fresh_index].version = old.same_as(fresh[fresh_index]) ? old.version : next_version_++;
    };

    for (std::size_t i = 0; i < prefix; ++i) {
        version(i, i);
    }

    for (std::size_t i = 0; i < suffix; ++i) {
        version(fresh.size() - 1 - i, rows_.size() - 1 - i);
    }

    for (std::size_t i = prefix; i < fresh.size() - suffix; ++i) {
        fresh[i].version = next_version_++;
    }

    std::size_t removed = rows_.size() - prefix - suffix;
    std::size_t added = fresh.size() - prefix - suffix;
    auto first = static_cast<int>(prefix);

    if (removed > 0) {
        beginRemoveRows({ }, first, first + static_cast<int>(removed) - 1);
        rows_.erase(rows_.begin() + static_cast<std::ptrdiff_t>(prefix), rows_.begin() + static_cast<std::ptrdiff_t>(prefix + removed));
        endRemoveRows();
    }

    if (added > 0) {
        beginInsertRows({ }, first, first + static_cast<int>(added) - 1);
        rows_.insert(rows_.begin() + static_cast<std::ptrdiff_t>(prefix), fresh.begin() + static_cast<std::ptrdiff_t>(prefix),
            fresh.begin() + static_cast<std::ptrdiff_t>(prefix + added));
        endInsertRows();
    }

    // Now rows line up with the fresh ones; report the kept rows that changed, in runs.
    int run = -1;

    for (int i = 0; i <= static_cast<int>(fresh.size()); ++i) {
        bool changed = i < static_cast<int>(fresh.size()) && rows_[static_cast<std::size_t>(i)].version != fresh[static_cast<std::size_t>(i)].version;

        if (changed && run < 0) {
            run = i;
        } else if (!changed && run >= 0) {
            for (int j = run; j < i; ++j) {
                rows_[static_cast<std::size_t>(j)] = fresh[static_cast<std::size_t>(j)];
            }

            emit dataChanged(index(run), index(i - 1));
            run = -1;
        }
    }
}

} // namespace binguschat::ui
