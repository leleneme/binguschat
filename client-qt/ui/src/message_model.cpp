// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "message_model.hpp"

#include "attachment_previews.hpp"
#include "avatar.hpp"
#include "emoji.hpp"
#include "error_text.hpp"
#include "guild_store.hpp"
#include "image_preview.hpp"
#include "linked_images.hpp"
#include "quick.hpp"
#include "saved_gifs.hpp"

#include <QImageReader>
#include <QLocale>
#include <QPainter>
#include <QPixmapCache>
#include <QUrl>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <ranges>
#include <span>
#include <string_view>
#include <tuple>
#include <unordered_map>

namespace binguschat::ui {

namespace {

    // Messages from one author closer together than this share a group.
    constexpr qint64 GROUP_GAP_SECONDS = 7 * 60;

    // Pages count their visitors with pictures smaller than this, in pixels.
    constexpr int SMALLEST_EMBED_IMAGE = 32;

    QDateTime local_time(core::WallTime time)
    {
        return QDateTime::fromMSecsSinceEpoch(time.time_since_epoch().count()).toLocalTime();
    }

    // What a build looks up by ID, indexed once: the guild's members (this member included) and the messages shown.
    struct Directory {
        const core::GuildState* state = nullptr;
        std::unordered_map<std::string_view, const core::Member*> members;
        std::unordered_map<std::string_view, const core::Message*> messages;
        std::unordered_map<std::string_view, const core::Emoji*> emojis;

        void index_emojis()
        {
            if (state == nullptr) {
                return;
            }

            emojis.reserve(state->emojis.size());

            for (const auto& emoji : state->emojis) {
                emojis.emplace(emoji.id, &emoji);
            }
        }

        [[nodiscard]] const core::Emoji* emoji(const std::string& id) const
        {
            if (state == nullptr) {
                return nullptr;
            }

            if (emojis.empty()) {
                auto found = std::ranges::find(state->emojis, id, &core::Emoji::id);
                return found == state->emojis.end() ? nullptr : &*found;
            }

            auto found = emojis.find(id);
            return found == emojis.end() ? nullptr : found->second;
        }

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
        return member ? member_name(*member) : qtTrId("message.unknown_member");
    }

    markdown::Document parse_content(const Directory& directory, const QString& content)
    {
        return markdown::parse(
            content, [&directory](const QString& id) { return QStringLiteral("@") + author_name(directory, id.toStdString()); },
            [&directory](const QString& id) {
                const core::Emoji* emoji = directory.emoji(id.toStdString());
                return emoji ? QString::fromStdString(emoji->name) : QString { };
            });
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
        row.author = member ? member_name(*member) : qtTrId("message.unknown_member");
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
            line.notice = qtTrId("message.original_message_could_not");
            return line;
        }

        if (deleted) {
            line.notice = qtTrId("message.original_message_deleted");
            return line;
        }

        line.author = QStringLiteral("@") + author_name(directory, author_id);
        line.author_color = role_color(directory.state, directory.member(author_id));

        if (content && !content->empty()) {
            line.text = markdown::plain_text(parse_content(directory, QString::fromStdString(*content))).simplified();
        }

        if (line.text.isEmpty() && attachments) {
            line.text = qtTrId("message.click_see_attachment");
        }

        return line;
    }

    bool previewable(const std::string& content_type)
    {
        return content_type == "image/png" || content_type == "image/jpeg" || content_type == "image/gif" || content_type == "image/webp";
    }

    constexpr QSize UNKNOWN_VIDEO_SIZE { 1280, 720 };

    // Guilds that do not look into videos send them without a type.
    bool named_like_video(const QString& filename)
    {
        return std::ranges::any_of(std::array { u".mp4", u".m4v", u".mov", u".webm", u".mkv" },
            [&](const char16_t* ending) { return filename.endsWith(QStringView { ending }, Qt::CaseInsensitive); });
    }

    AttachmentRow attachment_row(const core::Attachment& attachment)
    {
        AttachmentRow row { QString::fromStdString(attachment.id), QString::fromStdString(attachment.filename), attachment.size, { }, { }, { } };
        row.hash = QString::fromStdString(attachment.hash.value_or(""));
        row.thumbnail_hash = QString::fromStdString(attachment.thumbnail_hash.value_or(""));

        if (previewable(attachment.content_type) && attachment.width.value_or(0) > 0 && attachment.height.value_or(0) > 0
            && attachment.size <= MAX_PREVIEW_BYTES) {
            row.image = QSize { *attachment.width, *attachment.height };
        }

        if (attachment.content_type.starts_with("video/") && attachment.width.value_or(0) > 0 && attachment.height.value_or(0) > 0) {
            row.video = QSize { *attachment.width, *attachment.height };
        } else if (attachment.content_type == "application/octet-stream" && named_like_video(row.filename)) {
            row.video = UNKNOWN_VIDEO_SIZE;
        }

        return row;
    }

    // An unsent file is shown from where it is, when it is a picture or a video with a thumbnail.
    AttachmentRow pending_row(const core::PendingAttachment& attachment)
    {
        QString path = QString::fromStdU16String(attachment.path.u16string());
        AttachmentRow row { QString::fromStdString(attachment.attachment_id.value_or("")), QString::fromStdString(attachment.filename), 0, { }, { }, { } };

        if (QSize size = preview_image_size(path); size.isValid()) {
            row.image = size;
            row.local_file = path;
        } else if (!attachment.thumbnail.empty()) {
            QString thumbnail = QString::fromStdU16String(attachment.thumbnail.u16string());

            if (QSize shown = preview_image_size(thumbnail); shown.isValid()) {
                row.video = shown;
                row.local_file = thumbnail;
            }
        }

        return row;
    }

    QString kind_name(MessageRow::Kind kind)
    {
        switch (kind) {
        case MessageRow::Kind::START:
            return QStringLiteral("start");
        case MessageRow::Kind::OLDER:
            return QStringLiteral("older");
        case MessageRow::Kind::NEWER:
            return QStringLiteral("newer");
        case MessageRow::Kind::MESSAGE:
            return QStringLiteral("message");
        case MessageRow::Kind::PENDING:
            return QStringLiteral("pending");
        case MessageRow::Kind::PIN:
            return QStringLiteral("pin");
        }

        return { };
    }

    QVariant color_or_none(const QColor& color)
    {
        return color.isValid() ? QVariant { color } : QVariant { };
    }

    // The emoji's first shortcode, for tooltips; empty when the client does not know it.
    QString shortcode_of(const QString& text)
    {
        auto match = emoji::match_at(text, 0);

        if (!match || match->length != text.size()) {
            return { };
        }

        auto names = emoji::shortcodes(*match->emoji);
        return names.empty() ? QString { } : QStringLiteral(":%1:").arg(QString::fromUtf8(names.front().data(), static_cast<qsizetype>(names.front().size())));
    }

    QString reaction_tip(const ReactionChip& chip)
    {
        if (chip.me && chip.count == 1) {
            return qtTrId("message.you_reacted");
        }

        QString name = chip.name.isEmpty() ? shortcode_of(chip.emoji) : chip.name;
        QString who = chip.me ? qtTrId("message.you_others_reacted", chip.count - 1)
                              : qtTrId("message.members_reacted", chip.count);

        return name.isEmpty() ? who : QStringLiteral("%1 %2").arg(who, qtTrId("message.reacted_with").arg(name));
    }

    ReactionChip reaction_chip(const Directory& directory, const core::Reaction& reaction)
    {
        ReactionChip chip { QString::fromStdString(reaction.emoji), reaction.count, reaction.me, { }, { } };

        if (chip.emoji.startsWith(CUSTOM_REACTION_PREFIX)) {
            const core::Emoji* emoji = directory.emoji(reaction.emoji.substr(CUSTOM_REACTION_PREFIX.size()));

            chip.name = QStringLiteral(":%1:").arg(emoji ? QString::fromStdString(emoji->name) : qtTrId("message.emoji"));
            chip.hash = emoji ? QString::fromStdString(emoji->hash) : QString { };
        }

        return chip;
    }

    QVariant reply_of(const MessageRow& row)
    {
        if (!row.reply) {
            return { };
        }

        const ReplyLine& line = *row.reply;

        return QVariantMap {
            { QStringLiteral("author"), line.notice.isEmpty() ? line.author : QString { } },
            { QStringLiteral("author_color"), color_or_none(line.author_color) },
            { QStringLiteral("text"), line.notice.isEmpty() ? line.text : line.notice },
            { QStringLiteral("notice"), !line.notice.isEmpty() },
        };
    }

    // A pin entry's sentence in pieces that wrap like words: plain words, and the author, the pinned
    // message and the channel's pins as links that stay whole. `space`: a space comes before it.
    QVariantList pieces_of(const MessageRow& row)
    {
        QVariantList pieces;
        QString sentence = qtTrId("message.pinned_in_channel_see");
        bool space = false;

        auto add = [&](const QString& text, const QString& link) {
            pieces.push_back(QVariantMap { { QStringLiteral("text"), text }, { QStringLiteral("link"), link }, { QStringLiteral("space"), space } });
            space = false;
        };

        auto add_words = [&](const QString& words) {
            const QStringList split = words.split(u' ');

            for (qsizetype i = 0; i < split.size(); ++i) {
                space = space || i > 0;

                if (!split[i].isEmpty()) {
                    add(split[i], { });
                }
            }
        };

        qsizetype from = 0;

        for (qsizetype at = sentence.indexOf(u'%'); at >= 0 && at + 1 < sentence.size(); at = sentence.indexOf(u'%', at + 1)) {
            int number = sentence[at + 1].digitValue();

            if (number < 1 || number > 3) {
                continue;
            }

            add_words(sentence.mid(from, at - from));

            if (number == 1) {
                add(row.author, QStringLiteral("author"));
            } else if (number == 2) {
                add(qtTrId("message.message"), row.reply ? QStringLiteral("message") : QString { });
            } else {
                add(qtTrId("message.pinned_messages"), QStringLiteral("pins"));
            }

            from = at + 2;
        }

        add_words(sentence.mid(from));
        return pieces;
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
    return markdown::plain_text(parse_content(Directory { .state = state, .members = { }, .messages = { }, .emojis = { } }, content));
}

bool MessageRow::same_as(const MessageRow& other) const
{
    auto fields = [](const MessageRow& row) {
        return std::tie(row.kind, row.key, row.id, row.author_id, row.author, row.author_color, row.author_issuer, row.author_avatar, row.at,
            row.edited_at, row.text, row.edited, row.attachments, row.embeds, row.reply, row.reactions, row.deleted, row.mentions_me, row.own, row.pinned,
            row.failed, row.failure, row.group_start, row.day_start, row.place);
    };

    bool same_document = document == other.document || (document && other.document && *document == *other.document);
    return same_document && fields(*this) == fields(other);
}

MessageModel::MessageModel(QObject* parent)
    : QAbstractListModel { parent }
{
    connect(&SavedGifs::instance(), &SavedGifs::changed, this, [this] { refresh(STARS); });
}

void MessageModel::set_guild(const GuildStatePtr& state)
{
    guild_ = state;
    rebuild();
}

void MessageModel::set_messages(const ChannelMessagesPtr& messages)
{
    messages_ = messages;
    found_.reset();
    rebuild();
}

void MessageModel::set_found(const QList<FoundMessage>& messages, bool more, const QRegularExpression& highlight)
{
    messages_.reset();
    found_ = messages;
    found_more_ = more;
    highlight_ = highlight;
    rebuild();
}

void MessageModel::clear()
{
    beginResetModel();
    messages_.reset();
    found_.reset();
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
            tip += QStringLiteral("\n") + qtTrId("message.edited_at").arg(locale.toString(row.edited_at, QLocale::LongFormat));
        }

        return tip;
    }
    case KEY:
        return row.key;
    case KIND:
        return static_cast<int>(row.kind);
    case KIND_NAME:
        return kind_name(row.kind);
    case AUTHOR:
        return row.author;
    case AUTHOR_COLOR:
        return color_or_none(row.author_color);
    case AVATAR:
        return avatar_of(row);
    case TIME:
        return QLocale().toString(row.at.time(), QLocale::ShortFormat);
    case DATE:
        return row.place.isEmpty() ? QLocale().toString(row.at.date(), QLocale::LongFormat)
                                   : QStringLiteral("%1 · %2").arg(row.place, QLocale().toString(row.at.date(), QLocale::LongFormat));
    case GROUP_START:
        return row.group_start;
    case DAY_START:
        return row.day_start;
    case DELETED:
        return row.deleted;
    case FAILED:
        return row.failed;
    case STATUS:
        return row.failed ? qtTrId("message.not_sent_right_click").arg(row.failure) : row.failure;
    case MENTIONS_ME:
        return row.mentions_me;
    case HAS_TEXT:
        return row.deleted || row.has_text();
    case VERSION:
        return row.version;
    case REPLY:
        return reply_of(row);
    case ATTACHMENTS:
        return row.deleted ? QVariantList { } : attachments_of(row);
    case EMBEDS:
        return embeds_of(row);
    case STARS:
        return stars_of(row);
    case REACTIONS:
        return reactions_of(row);
    case PIECES:
        return row.kind == MessageRow::Kind::PIN ? pieces_of(row) : QVariantList { };
    default:
        return { };
    }
}

QHash<int, QByteArray> MessageModel::roleNames() const
{
    return {
        { KEY, "key" },
        { KIND_NAME, "kind" },
        { AUTHOR, "author" },
        { AUTHOR_COLOR, "author_color" },
        { AVATAR, "avatar" },
        { TIME, "time" },
        { DATE, "date" },
        { GROUP_START, "group_start" },
        { DAY_START, "day_start" },
        { DELETED, "deleted" },
        { FAILED, "failed" },
        { STATUS, "status" },
        { MENTIONS_ME, "mentions_me" },
        { HAS_TEXT, "has_text" },
        { VERSION, "version" },
        { REPLY, "reply" },
        { ATTACHMENTS, "attachments" },
        { STARS, "stars" },
        { EMBEDS, "embeds" },
        { REACTIONS, "reactions" },
        { PIECES, "pieces" },
        { Qt::DisplayRole, "title" },
    };
}

void MessageModel::set_avatars(AvatarStore* avatars)
{
    avatars_ = avatars;
    connect(avatars, &AvatarStore::changed, this, [this] { refresh(AVATAR); });
    connect(avatars, &AvatarStore::emoji_changed, this, [this] { refresh(REACTIONS); });
    refresh(AVATAR);
}

void MessageModel::set_previews(AttachmentPreviews* previews)
{
    previews_ = previews;
    connect(previews, &AttachmentPreviews::changed, this, [this] {
        refresh(ATTACHMENTS);
        refresh(STARS);
    });
    refresh(ATTACHMENTS);
}

void MessageModel::set_links(LinkedImages* links)
{
    links_ = links;
    update_links();
}

void MessageModel::update_links()
{
    if (messages_ && !found_) {
        rebuild();
    }
}

void MessageModel::add_linked_images(MessageRow& row) const
{
    if (links_ == nullptr || !row.document) {
        return;
    }

    bool shown = false;

    for (const QString& url : LinkedImages::links_in(*row.document)) {
        LinkedImage image = links_->find(url);

        if (image.state == LinkedImage::State::FAILED) {
            continue;
        }

        bool blocked = image.state == LinkedImage::State::BLOCKED;
        shown = !blocked;
        row.attachments.push_back({ { }, LinkedImages::file_name(url), 0, image.size, image.file, url, blocked });
    }

    // The picture stands for a link sent on its own.
    if (shown && LinkedImages::only_link(*row.document)) {
        row.document.reset();
    }
}

EmbedRow MessageModel::embed_row(const core::Embed& embed) const
{
    EmbedRow row {
        .url = QString::fromStdString(embed.url),
        .site = QString::fromStdString(embed.site_name),
        .title = QString::fromStdString(embed.title.value_or(std::string { })),
        .description = QString::fromStdString(embed.description.value_or(std::string { })),
        .image = { },
        .size = { },
        .file = { },
        .blocked = false,
        .video = QString::fromStdString(embed.video_url),
        .at = embed.published_at ? local_time(*embed.published_at) : QDateTime { },
    };

    if (links_ != nullptr && !embed.image_url.empty()) {
        QString url = QString::fromStdString(embed.image_url);
        LinkedImage image = links_->find(url);
        bool ready = image.state == LinkedImage::State::READY;
        bool small = ready && std::min(image.size.width(), image.size.height()) < SMALLEST_EMBED_IMAGE;

        if (image.state != LinkedImage::State::FAILED && !small) {
            row.image = url;
            row.file = image.file;
            row.blocked = image.state == LinkedImage::State::BLOCKED;
            row.size = ready ? image.size : QSize { embed.image_width.value_or(-1), embed.image_height.value_or(-1) };
        }
    }

    // A video can play without its picture.
    if (!row.video.isEmpty()) {
        row.blocked = false;

        if (row.size.isEmpty()) {
            row.size = UNKNOWN_VIDEO_SIZE;
        }
    }

    return row;
}

QString MessageModel::video_item(const AttachmentRow& attachment)
{
    return attachment.video.isValid() && !attachment.id.isEmpty() ? QStringLiteral("attachment:") + attachment.id : QString { };
}

QString MessageModel::video_item(const MessageRow& row, const EmbedRow& embed)
{
    return embed.video.isEmpty() ? QString { } : QStringLiteral("%1 %2").arg(row.key, embed.video);
}

QVariantList MessageModel::embeds_of(const MessageRow& row) const
{
    QVariantList list;

    for (const EmbedRow& embed : row.embeds) {
        if (!embed.image.isEmpty() && links_ != nullptr) {
            links_->load(embed.image);
        }

        QString source = embed.site;

        if (embed.at.isValid()) {
            source += (source.isEmpty() ? QString { } : QStringLiteral("  ·  ")) + QLocale().toString(embed.at, QLocale::ShortFormat);
        }

        list.push_back(QVariantMap {
            { QStringLiteral("url"), embed.url },
            { QStringLiteral("source"), source },
            { QStringLiteral("title"), embed.title },
            { QStringLiteral("description"), embed.description },
            { QStringLiteral("picture"), embed.size.isValid() && !embed.blocked },
            { QStringLiteral("blocked"), embed.blocked },
            { QStringLiteral("label"), embed.blocked ? qtTrId("message.show_image_from").arg(QUrl { embed.image }.host()) : QString { } },
            { QStringLiteral("width"), embed.size.width() },
            { QStringLiteral("height"), embed.size.height() },
            { QStringLiteral("file"), embed.file.isEmpty() ? QString { } : QUrl::fromLocalFile(embed.file).toString() },
            { QStringLiteral("animated"), animated(embed.file) },
            { QStringLiteral("video"), video_item(row, embed) },
        });
    }

    return list;
}

void MessageModel::set_self_avatar(const QString& file)
{
    self_avatar_ = file;
    refresh(AVATAR);
}

void MessageModel::refresh(Role role)
{
    if (!rows_.empty()) {
        emit dataChanged(index(0), index(rowCount() - 1), { role });
    }
}

QString MessageModel::avatar_of(const MessageRow& row) const
{
    QString file = row.own && !self_avatar_.isEmpty() ? self_avatar_
        : avatars_ != nullptr                          ? avatars_->file(row.author_issuer, row.author_avatar)
                                                       : QString { };

    return avatar_url(file, row.author, row.author_id);
}

QVariantList MessageModel::reactions_of(const MessageRow& row) const
{
    QVariantList list;
    QLocale locale;
    QString origin = messages_ ? QString::fromStdString(messages_->origin) : QString { };

    for (const ReactionChip& chip : row.reactions) {
        QString file = !chip.hash.isEmpty() && avatars_ != nullptr ? avatars_->emoji_file(origin, chip.hash) : QString { };
        bool animated = false;

        if (guild_ && !chip.hash.isEmpty()) {
            auto emoji = std::ranges::find(guild_->emojis, chip.hash.toStdString(), &core::Emoji::hash);
            animated = emoji != guild_->emojis.end() && emoji->animated;
        }

        list.push_back(QVariantMap {
            { QStringLiteral("emoji"), chip.emoji },
            { QStringLiteral("count"), locale.toString(chip.count) },
            { QStringLiteral("me"), chip.me },
            { QStringLiteral("tip"), reaction_tip(chip) },
            { QStringLiteral("name"), chip.name },
            { QStringLiteral("custom"), !chip.hash.isEmpty() },
            { QStringLiteral("picture"), file.isEmpty() ? QString { } : QUrl::fromLocalFile(file).toString() },
            { QStringLiteral("animated"), animated },
        });
    }

    return list;
}

QPixmap MessageModel::custom_emoji_image(const QString& id, int size, qreal ratio, QQuickPaintedItem* viewer, const QRectF& area) const
{
    if (!guild_ || avatars_ == nullptr || size <= 0) {
        return { };
    }

    auto emoji = std::ranges::find(guild_->emojis, id.toStdString(), &core::Emoji::id);

    if (emoji == guild_->emojis.end()) {
        return { };
    }

    QString file = avatars_->emoji_file(QString::fromStdString(guild_->origin), QString::fromStdString(emoji->hash));

    if (file.isEmpty()) {
        return { };
    }

    return emoji_pixmap(file, size, ratio, viewer, area);
}

QString MessageModel::file_of(const AttachmentRow& attachment) const
{
    if (!attachment.local_file.isEmpty()) {
        return attachment.local_file;
    }

    QString origin = messages_ ? QString::fromStdString(messages_->origin) : QString { };

    if (attachment.video.isValid() && previews_ != nullptr) {
        return previews_->thumbnail(origin, attachment.id, attachment.thumbnail_hash);
    }

    return attachment.image.isValid() && previews_ != nullptr ? previews_->file(origin, attachment.id, attachment.hash) : QString { };
}

bool MessageModel::animated(const QString& file) const
{
    if (file.isEmpty()) {
        return false;
    }

    auto known = animated_.constFind(file);

    if (known != animated_.cend()) {
        return *known;
    }

    // GIF and WebP files may hold a single picture.
    QImageReader reader { file };
    return *animated_.insert(file, reader.supportsAnimation() && reader.imageCount() != 1);
}

QStringList MessageModel::stars_of(const MessageRow& row) const
{
    const SavedGifs& saved = SavedGifs::instance();
    QStringList stars;

    for (const AttachmentRow& attachment : row.attachments) {
        QString key;

        if (row.kind == MessageRow::Kind::MESSAGE && animated(file_of(attachment))) {
            key = !attachment.link.isEmpty() ? attachment.link : saved.can_keep_files() ? saved.key_of(file_of(attachment)) : QString { };
        }

        stars.push_back(key.isEmpty() ? QString { } : saved.contains(key) ? QStringLiteral("saved") : QStringLiteral("unsaved"));
    }

    return stars;
}

void MessageModel::toggle_saved_gif(const MessageRow& row, int attachment)
{
    if (stars_of(row).value(attachment).isEmpty()) {
        return;
    }

    // A copy: saving updates the rows.
    AttachmentRow gif = row.attachments.at(attachment);

    if (gif.link.isEmpty()) {
        SavedGifs::instance().toggle_file(file_of(gif), gif.filename, gif.image);
    } else {
        SavedGifs::instance().toggle({ .title = gif.filename, .url = gif.link, .preview = gif.link, .size = gif.image });
    }
}

QVariantList MessageModel::attachments_of(const MessageRow& row) const
{
    QVariantList list;

    for (const AttachmentRow& attachment : row.attachments) {
        if (!attachment.link.isEmpty() && links_ != nullptr) {
            links_->load(attachment.link);
        }

        QString file = file_of(attachment);
        QSize shown = attachment.video.isValid() ? attachment.video : attachment.image;

        QString label = attachment.blocked ? qtTrId("message.show_image_from").arg(QUrl { attachment.link }.host())
            : attachment.size <= 0         ? attachment.filename
                                             : QStringLiteral("%1  ·  %2").arg(attachment.filename, QLocale().formattedDataSize(attachment.size));

        list.push_back(QVariantMap {
            { QStringLiteral("name"), attachment.filename },
            { QStringLiteral("link"), attachment.link },
            { QStringLiteral("label"), label },
            { QStringLiteral("sent"), !attachment.id.isEmpty() || attachment.blocked },
            { QStringLiteral("picture"), attachment.image.isValid() },
            { QStringLiteral("video"), video_item(attachment) },
            { QStringLiteral("width"), shown.width() },
            { QStringLiteral("height"), shown.height() },
            { QStringLiteral("file"), file.isEmpty() ? QString { } : QUrl::fromLocalFile(file).toString() },
            { QStringLiteral("animated"), animated(file) },
        });
    }

    return list;
}

std::vector<MessageRow> MessageModel::build_found()
{
    std::vector<MessageRow> rows;
    const core::GuildState* state = guild_.get();
    Directory directory { .state = state, .members = { }, .messages = { }, .emojis = { } };
    directory.index_emojis();
    QHash<QString, Parsed> parsed;
    const MessageRow* previous = nullptr;

    rows.reserve(static_cast<std::size_t>(found_->size()) + 1);

    for (const FoundMessage& message : *found_) {
        MessageRow row;
        row.key = QStringLiteral("m:") + message.id;
        row.id = message.id;
        row.at = message.at.toLocalTime();
        set_author(directory, message.author_id.toStdString(), row);

        auto cached = parsed_.find(row.id);
        QString source = message.content + QChar { 0x1f } + highlight_.pattern();

        if (cached == parsed_.end() || cached->state != state || cached->source != source) {
            render_text(directory, message.content, row);

            if (row.document && !highlight_.pattern().isEmpty()) {
                auto marked = std::make_shared<markdown::Document>(*row.document);
                markdown::mark_matches(*marked, highlight_);
                row.document = std::move(marked);
            }
        } else {
            row.document = cached->document;
            row.text = cached->text;
        }

        parsed.insert(row.id, Parsed { 0, state, row.document, row.text, source });

        for (const QString& filename : message.attachments) {
            row.attachments.push_back({ { }, filename, 0, { }, { }, { } });
        }

        if (state != nullptr) {
            row.mentions_me = message.content.contains(QStringLiteral("<@%1>").arg(QString::fromStdString(state->self.id)));
        }

        const core::Channel* channel = find_channel(state, message.channel_id);
        row.place = QStringLiteral("#") + (channel ? QString::fromStdString(channel->name) : qtTrId("message.unknown_channel"));
        row.day_start = previous == nullptr || previous->place != row.place || previous->at.date() != row.at.date();
        row.group_start = true;

        rows.push_back(std::move(row));
        previous = &rows.back();
    }

    if (found_more_) {
        MessageRow more;
        more.kind = MessageRow::Kind::NEWER;
        more.key = QStringLiteral("newer");
        rows.push_back(std::move(more));
    }

    parsed_ = std::move(parsed);
    return rows;
}

std::vector<MessageRow> MessageModel::build()
{
    std::vector<MessageRow> rows;

    if (found_) {
        return build_found();
    }

    if (!messages_) {
        return rows;
    }

    const core::GuildState* state = guild_.get();

    Directory directory { .state = state, .members = { }, .messages = { }, .emojis = { } };
    directory.index_emojis();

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
                parsed.insert(row.id, Parsed { message.revision, state, row.document, row.text, { } });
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

        if (!pin) {
            add_linked_images(row);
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
            for (const auto& embed : message.embeds) {
                row.embeds.push_back(embed_row(embed));
            }

            for (const auto& reaction : message.reactions) {
                row.reactions.push_back(reaction_chip(directory, reaction));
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

        add_linked_images(row);

        if (pending.state == core::PendingState::FAILED) {
            row.failed = true;
            row.failure = error_text(core::Failure { .code = pending.failure_code, .message = pending.failure_message });
        } else if (pending.attempts > 0) {
            row.failure = qtTrId("message.trying_again");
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

    // Rows are matched by key: those gone are removed and new ones inserted, in runs, so the rows that
    // stay keep their delegates however the window moved.
    QHash<QString, std::size_t> place;
    place.reserve(static_cast<qsizetype>(fresh.size()));

    for (std::size_t i = 0; i < fresh.size(); ++i) {
        place.insert(fresh[i].key, i);
    }

    // Kept rows must come in the same order; when they do not, every row is replaced.
    std::optional<std::size_t> last;
    bool ordered = true;

    for (const MessageRow& row : rows_) {
        auto found = place.constFind(row.key);

        if (found != place.cend()) {
            ordered = ordered && (!last || *found > *last);
            last = *found;
        }
    }

    for (std::size_t end = rows_.size(); end > 0;) {
        bool gone = !ordered || !place.contains(rows_[end - 1].key);

        if (!gone) {
            --end;
            continue;
        }

        std::size_t start = end - 1;

        while (start > 0 && (!ordered || !place.contains(rows_[start - 1].key))) {
            --start;
        }

        beginRemoveRows({ }, static_cast<int>(start), static_cast<int>(end) - 1);
        rows_.erase(rows_.begin() + static_cast<std::ptrdiff_t>(start), rows_.begin() + static_cast<std::ptrdiff_t>(end));
        endRemoveRows();
        end = start;
    }

    // Kept rows keep their version unless what they show changed; new rows get a new one.
    for (std::size_t i = 0, kept = 0; i < fresh.size(); ++i) {
        MessageRow& row = fresh[i];

        if (kept < rows_.size() && rows_[kept].key == row.key) {
            row.version = rows_[kept].same_as(row) ? rows_[kept].version : next_version_++;
            ++kept;
        } else {
            row.version = next_version_++;
        }
    }

    for (std::size_t i = 0; i < fresh.size();) {
        if (i < rows_.size() && rows_[i].key == fresh[i].key) {
            ++i;
            continue;
        }

        std::size_t end = i;

        while (end < fresh.size() && (i >= rows_.size() || rows_[i].key != fresh[end].key)) {
            ++end;
        }

        auto from = fresh.begin() + static_cast<std::ptrdiff_t>(i);

        beginInsertRows({ }, static_cast<int>(i), static_cast<int>(end) - 1);
        rows_.insert(rows_.begin() + static_cast<std::ptrdiff_t>(i), std::make_move_iterator(from),
            std::make_move_iterator(fresh.begin() + static_cast<std::ptrdiff_t>(end)));
        endInsertRows();
        i = end;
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
