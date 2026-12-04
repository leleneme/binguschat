// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "message_model.hpp"

#include "image_preview.hpp"

#include <QLocale>

#include <algorithm>
#include <cassert>
#include <ranges>
#include <span>
#include <string_view>
#include <tuple>
#include <unordered_map>

namespace binguschat::ui {

namespace {

    // Messages from one author closer together than this share a group.
    constexpr qint64 GROUP_GAP_SECONDS = 7 * 60;

    QDateTime local_time(core::WallTime time)
    {
        return QDateTime::fromMSecsSinceEpoch(time.time_since_epoch().count()).toLocalTime();
    }

    // What a build looks up by ID, indexed once: the guild's members (this member included) and the messages shown.
    struct Directory {
        const core::GuildState* state = nullptr;
        std::unordered_map<std::string_view, const core::Member*> members;
        std::unordered_map<std::string_view, const core::Message*> messages;

        // Without an index, the state is searched.
        [[nodiscard]] const core::Member* member(const std::string& id) const
        {
            if (members.empty()) {
                return find_member(state, id);
            }

            auto found = members.find(id);
            return found == members.end() ? nullptr : found->second;
        }
    };

    QString author_name(const Directory& directory, const std::string& id)
    {
        const core::Member* member = directory.member(id);
        return member ? member_name(*member) : MessageModel::tr("Unknown member");
    }

    markdown::Document parse_content(const Directory& directory, const QString& content)
    {
        return markdown::parse(content, [&directory](const QString& id) { return QStringLiteral("@") + author_name(directory, id.toStdString()); });
    }

    void render_text(const Directory& directory, const QString& content, MessageRow& row)
    {
        row.document = std::make_shared<const markdown::Document>(parse_content(directory, content));
        row.text = markdown::plain_text(*row.document);
    }

    void set_author(const Directory& directory, const std::string& id, MessageRow& row)
    {
        const core::Member* member = directory.member(id);

        row.author_id = QString::fromStdString(id);
        row.author = member ? member_name(*member) : MessageModel::tr("Unknown member");
        row.author_color = role_color(directory.state, member);
        row.own = directory.state != nullptr && directory.state->self.id == id;

        if (member != nullptr && member->avatar) {
            row.author_issuer = QString::fromStdString(member->issuer);
            row.author_avatar = QString::fromStdString(*member->avatar);
        }
    }

    // The answered message as loaded, which is newer than the guild's preview; else the preview.
    ReplyLine reply_line(const Directory& directory, const std::string& id, const std::optional<core::ReplyPreview>& preview)
    {
        ReplyLine line;
        line.id = QString::fromStdString(id);

        auto loaded = directory.messages.find(id);
        std::string author_id;
        std::optional<std::string> content;
        bool deleted = false;
        bool attachments = false;

        if (loaded != directory.messages.end()) {
            const core::Message& message = *loaded->second;

            line.cursor = QString::fromStdString(message.cursor);
            author_id = message.author_member_id;
            content = message.content;
            deleted = message.deleted;
            attachments = !message.attachments.empty();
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

        line.author = QStringLiteral("@") + author_name(directory, author_id);
        line.author_color = role_color(directory.state, directory.member(author_id));

        if (content && !content->empty()) {
            line.text = markdown::plain_text(parse_content(directory, QString::fromStdString(*content))).simplified();
        }

        if (line.text.isEmpty() && attachments) {
            line.text = MessageModel::tr("Click to see attachment");
        }

        return line;
    }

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

        if (QSize size = preview_image_size(path); size.isValid()) {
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
    return markdown::plain_text(parse_content(Directory { .state = state, .members = { }, .messages = { } }, content));
}

bool MessageRow::same_as(const MessageRow& other) const
{
    auto fields = [](const MessageRow& row) {
        return std::tie(row.kind, row.key, row.id, row.author_id, row.author, row.author_color, row.author_issuer, row.author_avatar, row.at,
            row.edited_at, row.text, row.edited, row.attachments, row.reply, row.reactions, row.deleted, row.mentions_me, row.own, row.pinned,
            row.failed, row.failure, row.group_start, row.day_start);
    };

    bool same_document = document == other.document || (document && other.document && *document == *other.document);
    return same_document && fields(*this) == fields(other);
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
    assert(index >= 0 && static_cast<std::size_t>(index) < rows_.size());
    return rows_[static_cast<std::size_t>(index)];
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

    Directory directory { .state = state, .members = { }, .messages = { } };

    if (state != nullptr) {
        directory.members.reserve(state->members.size() + 1);

        for (const auto& member : state->members) {
            directory.members.emplace(member.id, &member);
        }

        directory.members.insert_or_assign(state->self.id, &state->self);
    }

    directory.messages.reserve(messages_->messages.size());

    for (const auto& message : messages_->messages) {
        directory.messages.emplace(message->id, message.get());
    }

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

    for (const auto& shown : messages_->messages) {
        const core::Message& message = *shown;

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
        set_author(directory, message.author_member_id, row);

        if (message.edited_at && !message.deleted) {
            row.edited_at = local_time(*message.edited_at);
        }

        if (message.content && !message.deleted) {
            auto cached = parsed_.find(row.id);

            if (cached == parsed_.end() || cached->revision != message.revision || cached->state != state) {
                render_text(directory, QString::fromStdString(*message.content), row);
                parsed.insert(row.id, Parsed { message.revision, state, row.document, row.text });
            } else {
                row.document = cached->document;
                row.text = cached->text;
                parsed.insert(row.id, std::move(cached.value()));
            }
        }

        row.edited = row.edited_at.isValid();

        for (const auto& attachment : message.attachments) {
            row.attachments.push_back(attachment_row(attachment));
        }

        if (message.reply_to && !message.deleted) {
            row.reply = reply_line(directory, message.reply_to->id, message.reply_to);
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
        set_author(directory, self_id, row);
        row.own = true;
        render_text(directory, QString::fromStdString(pending.content), row);

        if (pending.reply_to_id) {
            row.reply = reply_line(directory, *pending.reply_to_id, std::nullopt);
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
    auto same_key = [](const MessageRow& a, const MessageRow& b) { return a.key == b.key; };

    auto prefix = static_cast<std::size_t>(std::ranges::mismatch(rows_, fresh, same_key).in1 - rows_.begin());
    std::span<MessageRow> old_rest = std::span { rows_ }.subspan(prefix);
    std::span<MessageRow> new_rest = std::span { fresh }.subspan(prefix);

    auto old_back = old_rest | std::views::reverse;
    auto new_back = new_rest | std::views::reverse;
    auto suffix = static_cast<std::size_t>(std::ranges::distance(old_back.begin(), std::ranges::mismatch(old_back, new_back, same_key).in1));

    // Kept rows keep their version unless what they show changed; new rows get a new one.
    auto keep_version = [&](MessageRow& row, const MessageRow& old) { row.version = old.same_as(row) ? old.version : next_version_++; };

    for (auto [row, old] : std::views::zip(std::span { fresh }.first(prefix), std::span { rows_ }.first(prefix))) {
        keep_version(row, old);
    }

    for (auto [row, old] : std::views::zip(std::span { fresh }.last(suffix), std::span { rows_ }.last(suffix))) {
        keep_version(row, old);
    }

    std::size_t removed = old_rest.size() - suffix;
    std::size_t added = new_rest.size() - suffix;

    for (MessageRow& row : new_rest.first(added)) {
        row.version = next_version_++;
    }

    auto first = static_cast<int>(prefix);

    if (removed > 0) {
        beginRemoveRows({ }, first, first + static_cast<int>(removed) - 1);
        rows_.erase(rows_.begin() + static_cast<std::ptrdiff_t>(prefix), rows_.begin() + static_cast<std::ptrdiff_t>(prefix + removed));
        endRemoveRows();
    }

    if (added > 0) {
        auto from = fresh.begin() + static_cast<std::ptrdiff_t>(prefix);

        beginInsertRows({ }, first, first + static_cast<int>(added) - 1);
        rows_.insert(rows_.begin() + static_cast<std::ptrdiff_t>(prefix), std::make_move_iterator(from),
            std::make_move_iterator(from + static_cast<std::ptrdiff_t>(added)));
        endInsertRows();
    }

    // Now rows line up with the fresh ones; report the kept rows that changed, in runs.
    std::optional<std::size_t> run;

    for (std::size_t i = 0; i <= fresh.size(); ++i) {
        bool changed = i < fresh.size() && rows_[i].version != fresh[i].version;

        if (changed && !run) {
            run = i;
        } else if (!changed && run) {
            for (std::size_t j = *run; j < i; ++j) {
                rows_[j] = std::move(fresh[j]);
            }

            emit dataChanged(index(static_cast<int>(*run)), index(static_cast<int>(i) - 1));
            run.reset();
        }
    }
}

} // namespace binguschat::ui
