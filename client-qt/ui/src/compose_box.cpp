// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "compose_box.hpp"

#include "avatar.hpp"
#include "custom_emoji_object.hpp"
#include "emoji.hpp"
#include "emoji_markup.hpp"
#include "emoji_shortcode.hpp"
#include "guild_store.hpp"
#include "image_preview.hpp"
#include "video_thumbnails.hpp"
#include "message_model.hpp"
#include "quick.hpp"

#include <QAbstractTextDocumentLayout>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QLocale>
#include <QMimeData>
#include <QPixmap>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QUrl>

#include <algorithm>

namespace binguschat::ui {

namespace {

    // The counter shows once the message comes this close to the limit.
    constexpr int COUNTER_FROM = 200;

    bool word_character(QChar c)
    {
        return c.isLetterOrNumber() || c == u'_';
    }

    QString seconds_text(int seconds)
    {
        if (seconds % 3600 == 0) {
            return qtTrId("composer.hours", seconds / 3600);
        }

        if (seconds % 60 == 0) {
            return qtTrId("composer.minutes", seconds / 60);
        }

        return qtTrId("composer.seconds", seconds);
    }

} // namespace

ComposeBox::ComposeBox(QObject* parent)
    : QObject { parent }
    , emoji_object_ { new CustomEmojiObject { this } }
{
}

QQuickTextDocument* ComposeBox::document() const
{
    return document_;
}

void ComposeBox::set_document(QQuickTextDocument* document)
{
    if (document == document_) {
        return;
    }

    if (QTextDocument* old = text_document()) {
        old->disconnect(this);
    }

    document_ = document;

    if (QTextDocument* text = text_document()) {
        text->documentLayout()->registerHandler(CustomEmojiObject::TYPE, emoji_object_);

        connect(text, &QTextDocument::contentsChanged, this, &ComposeBox::text_changed);

        // A colon typed (not pasted, not deleted back to) may close a shortcode.
        connect(text, &QTextDocument::contentsChange, this, [this, text](int position, int removed, int added) {
            colon_typed_ = !loading_ && removed == 0 && added == 1 && text->characterAt(position) == u':';
        });
    }

    emit document_changed();
    emit changed();
}

void ComposeBox::set_field_rect(const QRectF& rect)
{
    if (rect != field_rect_) {
        field_rect_ = rect;
        emit field_changed();
    }
}

void ComposeBox::set_field_height(int height)
{
    if (height != field_height_) {
        field_height_ = height;
        emit field_changed();
    }
}

QTextDocument* ComposeBox::text_document() const
{
    return document_ != nullptr ? document_->textDocument() : nullptr;
}

QTextCursor ComposeBox::cursor() const
{
    QTextDocument* text = text_document();

    if (text == nullptr) {
        return { };
    }

    int last = text->characterCount() - 1;
    QTextCursor cursor { text };
    cursor.setPosition(std::clamp(selection_start_ != selection_end_ && cursor_position_ == selection_start_ ? selection_end_ : selection_start_, 0, last));
    cursor.setPosition(std::clamp(cursor_position_, 0, last), QTextCursor::KeepAnchor);
    return cursor;
}

void ComposeBox::apply(const QTextCursor& cursor)
{
    cursor_position_ = cursor.position();
    selection_start_ = cursor.selectionStart();
    selection_end_ = cursor.selectionEnd();
    emit cursor_requested(cursor.position());
}

QString ComposeBox::plain() const
{
    QTextDocument* text = text_document();
    return text != nullptr ? text->toPlainText() : QString { };
}

QString ComposeBox::text() const
{
    return flatten(plain(), 0, false);
}

QString ComposeBox::wire_text() const
{
    return flatten(plain(), 0, true);
}

// `piece` is the document's text from `offset`; each emoji is one character in it.
QString ComposeBox::flatten(const QString& piece, qsizetype offset, bool wire) const
{
    if (!piece.contains(QChar::ObjectReplacementCharacter)) {
        return piece;
    }

    QString flat;
    qsizetype from = 0;

    for (qsizetype at = piece.indexOf(QChar::ObjectReplacementCharacter); at >= 0; at = piece.indexOf(QChar::ObjectReplacementCharacter, at + 1)) {
        flat += piece.mid(from, at - from);
        from = at + 1;

        QTextCursor cursor { text_document() };
        cursor.setPosition(static_cast<int>(offset + at) + 1);

        QString id = CustomEmojiObject::id_of(cursor.charFormat());

        if (id.isEmpty()) {
            continue;
        }

        QString name = emoji_names_.value(id, cursor.charFormat().stringProperty(CustomEmojiObject::NAME));
        flat += wire ? QStringLiteral("<:%1:%2>").arg(name, id) : QStringLiteral(":%1:").arg(name);
    }

    flat += piece.mid(from);
    return flat;
}

void ComposeBox::insert_emoji(QTextCursor& cursor, const QString& id) const
{
    cursor.insertText(QString { QChar::ObjectReplacementCharacter }, CustomEmojiObject::format(id, emoji_names_.value(id), cursor.document()->defaultFont()));
}

// <:name:id> of the guild's emoji, and with `shortcodes` :name:, become the emoji; other text stays.
void ComposeBox::insert_text(QTextCursor& cursor, const QString& text, bool shortcodes) const
{
    static const QString UUID = QStringLiteral("[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}");
    static const QRegularExpression WIRE { QStringLiteral("<:[A-Za-z0-9_]{2,32}:(%1)>").arg(UUID) };
    static const QRegularExpression ANY { QStringLiteral("<:[A-Za-z0-9_]{2,32}:(%1)>|(?<!\\w):([A-Za-z0-9_]{2,32}):(?!\\w)").arg(UUID), QRegularExpression::UseUnicodePropertiesOption };

    QTextCharFormat base;
    qsizetype from = 0;

    if (!emoji_names_.isEmpty()) {
        for (const auto& match : (shortcodes ? ANY : WIRE).globalMatch(text)) {
            QString id = match.captured(1);

            if (id.isEmpty()) {
                QString name = match.captured(2);
                auto found = emoji_ids_.constFind(name);
                id = found != emoji_ids_.constEnd() ? *found : emoji_ids_lower_.value(name.toLower());
            }

            // Unknown emoji stay as they were, so editing keeps them.
            if (!emoji_names_.contains(id)) {
                continue;
            }

            cursor.insertText(text.mid(from, match.capturedStart() - from), base);
            insert_emoji(cursor, id);
            from = match.capturedEnd();
        }
    }

    cursor.insertText(text.mid(from), base);
}

bool ComposeBox::copy(bool cut)
{
    QTextCursor cursor = this->cursor();

    if (!cursor.hasSelection()) {
        return false;
    }

    QString selected = plain().mid(cursor.selectionStart(), cursor.selectionEnd() - cursor.selectionStart());

    if (!selected.contains(QChar::ObjectReplacementCharacter)) {
        return false;
    }

    QGuiApplication::clipboard()->setText(flatten(selected, cursor.selectionStart(), false));

    if (cut) {
        cursor.removeSelectedText();
        apply(cursor);
    }

    return true;
}

void ComposeBox::set_text(const QString& text)
{
    if (QTextDocument* document = text_document()) {
        document->clear();

        QTextCursor cursor { document };
        insert_text(cursor, text, false);
        document->clearUndoRedoStacks();

        emit cursor_requested(document->characterCount() - 1);
    }
}

void ComposeBox::load(const QString& text)
{
    loading_ = true;
    set_text(text);
    loading_ = false;
}

void ComposeBox::text_changed()
{
    emit changed();

    if (!loading_ && !editing()) {
        emit draft_changed();
    }
}

bool ComposeBox::editing() const noexcept
{
    return !editing_id_.isEmpty();
}

bool ComposeBox::replying() const noexcept
{
    return !reply_id_.isEmpty() && !editing();
}

QVariantList ComposeBox::file_list() const
{
    return file_list_;
}

bool ComposeBox::can_attach() const noexcept
{
    return !editing() && files_.size() < MAX_FILES;
}

int ComposeBox::remaining() const
{
    return MAX_LENGTH - static_cast<int>(to_wire(wire_text()).toUcs4().size());
}

bool ComposeBox::counter_shown() const
{
    return remaining() < COUNTER_FROM;
}

QString ComposeBox::counter_tip() const
{
    int left = remaining();
    return left < 0 ? qtTrId("composer.too_long_by_characters", -left) : qtTrId("composer.characters_left", left);
}

QString ComposeBox::drop_text() const
{
    return qtTrId("composer.drop_attach").arg(channel_name_);
}

bool ComposeBox::completing() const noexcept
{
    return !entries_.empty();
}

QVariantList ComposeBox::completion_list() const
{
    QVariantList list;

    for (const Completion& entry : entries_) {
        QString avatar;

        if (completing_mention_) {
            QString file = entry.self && !self_avatar_.isEmpty() ? self_avatar_
                : avatars_ != nullptr                           ? avatars_->file(entry.issuer, entry.avatar)
                                                                : QString { };
            avatar = avatar_url(file, entry.label, entry.key);
        }

        QString picture = entry.emoji != nullptr ? EmojiMarkup::source(emoji::text(*entry.emoji)) : QString { };

        if (!entry.custom_hash.isEmpty() && avatars_ != nullptr) {
            QString file = avatars_->emoji_file(origin_, entry.custom_hash);
            picture = file.isEmpty() ? QString { } : QUrl::fromLocalFile(file).toString();
        }

        list.push_back(QVariantMap {
            { QStringLiteral("label"), entry.label },
            { QStringLiteral("detail"), entry.detail },
            { QStringLiteral("avatar"), avatar },
            { QStringLiteral("picture"), picture },
            { QStringLiteral("animated"), entry.custom_animated },
        });
    }

    return list;
}

QPixmap ComposeBox::custom_image(const QString& id, int size, qreal ratio, QQuickPaintedItem* viewer, const QRectF& area) const
{
    if (avatars_ == nullptr || size <= 0) {
        return { };
    }

    QString file = avatars_->emoji_file(origin_, emoji_hashes_.value(id));
    return file.isEmpty() ? QPixmap { } : emoji_pixmap(file, size, ratio, viewer, area);
}

void ComposeBox::set_avatars(AvatarStore* avatars)
{
    avatars_ = avatars;

    connect(avatars, &AvatarStore::changed, this, [this] {
        if (completing_mention_) {
            emit completions_changed();
        }
    });

    connect(avatars, &AvatarStore::emoji_changed, this, [this] {
        emit custom_images_changed();

        if (!entries_.empty() && !completing_mention_) {
            emit completions_changed();
        }
    });
}

void ComposeBox::set_self_avatar(const QString& file)
{
    self_avatar_ = file;
}

void ComposeBox::set_paste_directory(const QString& directory)
{
    paste_directory_ = directory;
}

void ComposeBox::set_thumbnails(VideoThumbnails& thumbnails)
{
    thumbnails_ = &thumbnails;
    connect(thumbnails_, &VideoThumbnails::changed, this, &ComposeBox::rebuild_files);
}

void ComposeBox::set_dropping(bool dropping)
{
    if (dropping != dropping_) {
        dropping_ = dropping;
        emit changed();
    }
}

void ComposeBox::set_bottom_margin(int margin)
{
    if (margin != bottom_margin_) {
        bottom_margin_ = margin;
        emit changed();
    }
}

void ComposeBox::set_typing(const QString& typing)
{
    if (typing != typing_) {
        typing_ = typing;
        emit typing_changed();
    }
}

void ComposeBox::set_channel(const GuildStatePtr& state, const QString& channel_id)
{
    const core::Channel* channel = find_channel(state.get(), channel_id);

    // Names picked from the list belong to the guild they were picked in.
    QString origin = state ? QString::fromStdString(state->origin) : QString { };

    if (origin != origin_) {
        picked_.clear();
        origin_ = origin;
    }

    hide_completions();
    wire_names_.reset();
    members_.clear();
    names_by_id_.clear();
    suggestions_.clear();
    emoji_ids_.clear();
    emoji_ids_lower_.clear();
    emoji_names_.clear();
    emoji_hashes_.clear();
    animated_emojis_.clear();

    if (state) {
        for (const core::Emoji& emoji : state->emojis) {
            QString name = QString::fromStdString(emoji.name);
            QString id = QString::fromStdString(emoji.id);

            emoji_ids_.insert(name, id);
            emoji_ids_lower_.insert(name.toLower(), id);
            emoji_names_.insert(id, name);
            emoji_hashes_.insert(id, QString::fromStdString(emoji.hash));

            if (emoji.animated) {
                animated_emojis_.insert(id);
            }
        }

        auto add = [&](const core::Member& member) {
            QString name = member_name(member);
            QString id = QString::fromStdString(member.id);

            names_by_id_.insert(id, name);

            if (!members_.contains(name)) {
                members_.insert(name, id);
            }

            suggestions_.push_back({ id, name, QString::fromStdString(member.username.value_or("")), QString::fromStdString(member.issuer),
                QString::fromStdString(member.avatar.value_or("")), member.id == state->self.id });
        };

        for (const auto& member : state->members) {
            add(member);
        }

        if (!names_by_id_.contains(QString::fromStdString(state->self.id))) {
            add(state->self);
        }
    }

    channel_name_ = channel ? QString::fromStdString(channel->name) : QString { };
    placeholder_ = qtTrId("composer.message").arg(channel_name_);

    if (channel && channel->slowmode_seconds > 0 && !channel->permissions.manage_messages) {
        placeholder_ += qtTrId("composer.slowmode_one_message_every").arg(seconds_text(channel->slowmode_seconds));
    }

    can_send_ = channel != nullptr && channel->permissions.send_messages;
    blocked_text_ = channel ? qtTrId("composer.you_do_not_have").arg(channel_name_) : QString { };

    if (!can_send_) {
        cancel_edit();
        cancel_reply();
    }

    emit changed();
}

QString ComposeBox::draft() const
{
    return editing() ? stashed_draft_ : to_wire(wire_text());
}

void ComposeBox::set_draft(const QString& content)
{
    if (editing()) {
        stashed_draft_ = content;
        return;
    }

    load(from_wire(content));
}

QStringList ComposeBox::files() const
{
    return editing() ? stashed_files_ : files_;
}

void ComposeBox::clear_files()
{
    if (editing()) {
        stashed_files_.clear();
        return;
    }

    files_.clear();
    rebuild_files();
    emit changed();
}

QStringList ComposeBox::local_files(const QMimeData* data)
{
    if (data == nullptr || !data->hasUrls()) {
        return { };
    }

    return local_files(data->urls());
}

QStringList ComposeBox::local_files(const QList<QUrl>& urls)
{
    QStringList paths;

    for (const QUrl& url : urls) {
        if (!url.isLocalFile()) {
            return { };
        }

        paths.push_back(url.toLocalFile());
    }

    return paths;
}

bool ComposeBox::paste()
{
    const QMimeData* data = QGuiApplication::clipboard()->mimeData();

    // Files become attachments, not their paths as text.
    if (QStringList paths = local_files(data); !paths.isEmpty()) {
        add_files(paths);
        return true;
    }

    // A screenshot or a copied picture, but not text that some program also offers as an image.
    if (data != nullptr && data->hasImage() && !data->hasText()) {
        if (auto image = qvariant_cast<QImage>(data->imageData()); !image.isNull()) {
            attach_image(image);
        }

        return true;
    }

    // :name: of the guild's emoji in pasted text becomes the emoji.
    if (data != nullptr && data->hasText() && !emoji_ids_.isEmpty() && data->text().contains(u':')) {
        QTextCursor cursor = this->cursor();

        if (!cursor.isNull()) {
            cursor.beginEditBlock();
            insert_text(cursor, data->text(), true);
            cursor.endEditBlock();
            apply(cursor);
            return true;
        }
    }

    return false;
}

void ComposeBox::attach_image(const QImage& image)
{
    if (editing()) {
        emit notice(qtTrId("composer.files_cannot_added_message"));
        return;
    }

    QDir directory { paste_directory_.isEmpty() ? QDir::tempPath() + QStringLiteral("/binguschat-pasted") : paste_directory_ };

    if (!directory.mkpath(QStringLiteral("."))) {
        emit notice(qtTrId("composer.pasted_picture_could_not"));
        return;
    }

    QFile::setPermissions(directory.absolutePath(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

    // Pictures stay until their message is sent, which may be after a restart; a week is plenty.
    QDateTime week_ago = QDateTime::currentDateTime().addDays(-7);

    for (const QFileInfo& old : directory.entryInfoList(QDir::Files)) {
        if (old.lastModified() < week_ago) {
            QFile::remove(old.absoluteFilePath());
        }
    }

    QString name = QStringLiteral("image-%1.png").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")));
    QString path = directory.filePath(name);
    QSaveFile file { path };

    if (!file.open(QIODevice::WriteOnly) || !image.save(&file, "PNG") || !file.commit()) {
        emit notice(qtTrId("composer.pasted_picture_could_not"));
        return;
    }

    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    add_files({ path });
}

void ComposeBox::add_files(const QStringList& paths)
{
    if (paths.isEmpty()) {
        return;
    }

    if (editing()) {
        emit notice(qtTrId("composer.files_cannot_added_message"));
        return;
    }

    for (const QString& path : paths) {
        QFileInfo info { path };

        if (!info.isFile() || !info.isReadable()) {
            emit notice(qtTrId("composer.cannot_read").arg(info.fileName()));
            continue;
        }

        if (info.size() == 0) {
            emit notice(qtTrId("composer.empty_empty_files_cannot").arg(info.fileName()));
            continue;
        }

        QString absolute = info.absoluteFilePath();

        if (files_.contains(absolute)) {
            continue;
        }

        if (files_.size() >= MAX_FILES) {
            emit notice(qtTrId("composer.at_most_files_go", MAX_FILES));
            break;
        }

        files_.push_back(absolute);
    }

    rebuild_files();
    emit changed();
}

void ComposeBox::rebuild_files()
{
    file_list_.clear();

    for (const QString& path : files_) {
        QFileInfo info { path };
        bool picture = preview_image_size(path).isValid();
        QString thumbnail = picture || thumbnails_ == nullptr ? QString { } : thumbnails_->file(path);

        file_list_.push_back(QVariantMap {
            { QStringLiteral("path"), path },
            { QStringLiteral("name"), info.fileName() },
            { QStringLiteral("url"), QUrl::fromLocalFile(thumbnail.isEmpty() ? path : thumbnail).toString() },
            { QStringLiteral("tip"), QStringLiteral("%1 (%2)").arg(path, QLocale().formattedDataSize(info.size(), 1, QLocale::DataSizeTraditionalFormat)) },
            { QStringLiteral("picture"), picture },
            { QStringLiteral("video"), !thumbnail.isEmpty() },
            { QStringLiteral("animated"), picture && QImageReader { path }.supportsAnimation() },
        });
    }

    emit files_changed();
}

void ComposeBox::remove_file(const QString& path)
{
    files_.removeAll(path);
    rebuild_files();
    emit changed();
    emit focus_requested();
}

void ComposeBox::view_file(const QString& path)
{
    emit file_view_requested(path);
}

void ComposeBox::start_edit(const QString& message_id, const QString& content, int revision)
{
    if (!editing()) {
        stashed_draft_ = to_wire(wire_text());
        stashed_files_ = files_;
        files_.clear();
    }

    editing_id_ = message_id;
    editing_revision_ = revision;
    editing_original_ = content;

    load(from_wire(content));
    rebuild_files();
    emit changed();
    emit focus_requested();
}

void ComposeBox::cancel_edit()
{
    if (!editing()) {
        return;
    }

    editing_id_.clear();
    editing_revision_ = 0;
    editing_original_.clear();
    files_ = std::exchange(stashed_files_, { });

    load(from_wire(std::exchange(stashed_draft_, { })));
    rebuild_files();
    emit changed();
}

QString ComposeBox::editing_id() const
{
    return editing_id_;
}

void ComposeBox::start_reply(const QString& message_id, const QString& author, const QColor& author_color)
{
    if (editing()) {
        return;
    }

    reply_id_ = message_id;
    reply_author_ = author;
    reply_color_ = author_color;

    emit changed();
    emit focus_requested();
}

void ComposeBox::cancel_reply()
{
    if (!reply_id_.isEmpty()) {
        reply_id_.clear();
        emit changed();
    }
}

QString ComposeBox::reply_id() const
{
    return reply_id_;
}

void ComposeBox::request_attach()
{
    emit attach_requested();
}

void ComposeBox::request_emoji(QPointF corner)
{
    emit emoji_requested(corner);
}

void ComposeBox::request_gifs(QPointF corner)
{
    emit gifs_requested(corner);
}

QString ComposeBox::to_wire(const QString& text) const
{
    return mentions_to_wire(emoji_to_wire(text));
}

// :name: of the guild's custom emoji as <:name:id>; the same name in code stays as it is.
QString ComposeBox::emoji_to_wire(const QString& text) const
{
    if (emoji_ids_.isEmpty() || !text.contains(u':')) {
        return text;
    }

    QString wire;
    qsizetype i = 0;

    while (i < text.size()) {
        if (text[i] == u':' && (i == 0 || !word_character(text[i - 1]))) {
            qsizetype end = i + 1;

            while (end < text.size() && word_character(text[end])) {
                ++end;
            }

            if (end < text.size() && text[end] == u':' && end > i + 1 && (end + 1 >= text.size() || !word_character(text[end + 1]))) {
                QString name = text.mid(i + 1, end - i - 1);
                auto found = emoji_ids_.constFind(name);
                QString id = found != emoji_ids_.constEnd() ? *found : emoji_ids_lower_.value(name.toLower());

                if (!id.isEmpty() && !emoji::in_code(QStringView { text }.first(i))) {
                    wire += QStringLiteral("<:%1:%2>").arg(emoji_names_.value(id), id);
                    i = end + 1;
                    continue;
                }
            }
        }

        wire += text[i];
        ++i;
    }

    return wire;
}

QString ComposeBox::mentions_to_wire(const QString& text) const
{
    if (!text.contains(u'@')) {
        return text;
    }

    if (!wire_names_) {
        // Longest names first, so "@Lena M" wins over "@Lena"; picked names over others like them.
        QList<QPair<QString, QString>> names;

        for (auto it = picked_.begin(); it != picked_.end(); ++it) {
            names.push_back({ it.key(), it.value() });
        }

        for (auto it = members_.begin(); it != members_.end(); ++it) {
            if (!picked_.contains(it.key())) {
                names.push_back({ it.key(), it.value() });
            }
        }

        std::ranges::stable_sort(names, [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
        wire_names_ = std::move(names);
    }

    const auto& names = *wire_names_;
    QString wire;
    qsizetype i = 0;

    while (i < text.size()) {
        bool starts = text[i] == u'@' && (i == 0 || !word_character(text[i - 1]));
        bool replaced = false;

        if (starts) {
            for (const auto& [name, id] : names) {
                qsizetype end = i + 1 + name.size();

                if (QStringView { text }.mid(i + 1, name.size()) == name && (end >= text.size() || !word_character(text[end]))) {
                    wire += QStringLiteral("<@") + id + QStringLiteral(">");
                    i = end;
                    replaced = true;
                    break;
                }
            }
        }

        if (!replaced) {
            wire += text[i];
            ++i;
        }
    }

    return wire;
}

QString ComposeBox::from_wire(const QString& content)
{
    static const QRegularExpression MENTION { QStringLiteral("<@([0-9A-Za-z-]{1,64})>") };

    QString text;
    qsizetype from = 0;

    for (const auto& match : MENTION.globalMatch(content)) {
        auto name = names_by_id_.find(match.captured(1));

        // Unknown members stay as they were, so editing keeps the mention.
        if (name == names_by_id_.end()) {
            continue;
        }

        text += content.mid(from, match.capturedStart() - from);
        text += QStringLiteral("@") + *name;
        picked_.insert(*name, match.captured(1));
        wire_names_.reset();
        from = match.capturedEnd();
    }

    text += content.mid(from);
    return text;
}

bool ComposeBox::key(int key, int modifier_bits)
{
    auto modifiers = Qt::KeyboardModifiers::fromInt(static_cast<QFlags<Qt::KeyboardModifier>::Int>(modifier_bits));
    bool plain = (modifiers & ~Qt::KeypadModifier) == Qt::NoModifier;

    if (completing() && plain) {
        switch (key) {
        case Qt::Key_Up:
        case Qt::Key_Down: {
            int count = static_cast<int>(entries_.size());
            current_ = ((current_ + (key == Qt::Key_Up ? -1 : 1)) % count + count) % count;
            emit completions_changed();
            return true;
        }
        case Qt::Key_Return:
        case Qt::Key_Enter:
            pick_completion(current_);
            return true;
        case Qt::Key_Escape:
            hide_completions();
            return true;
        default:
            break;
        }
    }

    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        // Shift+Enter (or any other modifier) is a new line.
        if (plain) {
            submit();
            return true;
        }

        if (modifiers.testFlag(Qt::ShiftModifier)) {
            insert(QStringLiteral("\n"));
            return true;
        }

        return false;
    case Qt::Key_Escape:
        if (editing()) {
            cancel_edit();
            return true;
        }

        if (!reply_id_.isEmpty()) {
            cancel_reply();
            return true;
        }

        return false;
    case Qt::Key_Up:
        if (plain && !editing() && text().isEmpty()) {
            emit edit_last_requested();
            return true;
        }

        return false;
    default:
        return false;
    }
}

bool ComposeBox::tab()
{
    if (!completing()) {
        return false;
    }

    pick_completion(current_);
    return true;
}

void ComposeBox::insert(const QString& text)
{
    QTextCursor cursor = this->cursor();

    if (cursor.isNull()) {
        return;
    }

    insert_text(cursor, text, false);
    apply(cursor);
}

void ComposeBox::set_cursor(int position, int selection_start, int selection_end)
{
    bool moved = position != cursor_position_ || (selection_start == selection_end) != (selection_start_ == selection_end_);

    cursor_position_ = position;
    selection_start_ = selection_start;
    selection_end_ = selection_end;

    if (moved) {
        update_completion();
    }
}

void ComposeBox::submit()
{
    if (!can_send_) {
        return;
    }

    QString text = wire_text();

    // Trailing blanks are dropped; leading ones may be indentation.
    while (!text.isEmpty() && text.back().isSpace()) {
        text.chop(1);
    }

    QString wire = to_wire(text);
    qsizetype length = wire.toUcs4().size();

    if (length > MAX_LENGTH) {
        emit notice(qtTrId("composer.message_characters_too_long", static_cast<int>(length - MAX_LENGTH)));
        return;
    }

    if (editing()) {
        if (text.trimmed().isEmpty()) {
            emit notice(qtTrId("composer.message_cannot_empty_remove"));
            return;
        }

        if (wire != editing_original_) {
            emit edit_requested(editing_id_, wire, editing_revision_);
        }

        cancel_edit();
        return;
    }

    if (text.trimmed().isEmpty() && files_.isEmpty()) {
        return;
    }

    QString reply_to = std::exchange(reply_id_, { });
    QStringList files = std::exchange(files_, { });
    emit send_requested(text.trimmed().isEmpty() ? QString { } : wire, files, reply_to);

    rebuild_files();
    set_text({ });
    emit changed();
}

void ComposeBox::send_alone(const QString& content, const QStringList& files)
{
    if (!can_send_ || editing()) {
        return;
    }

    QString reply_to = std::exchange(reply_id_, { });
    emit send_requested(content, files, reply_to);
    emit changed();
}

void ComposeBox::update_completion()
{
    if (update_mention_completion()) {
        return;
    }

    update_shortcode_completion();
}

bool ComposeBox::update_mention_completion()
{
    QTextCursor cursor = this->cursor();
    QString before = cursor.block().text().left(cursor.positionInBlock());
    qsizetype at = before.lastIndexOf(u'@');

    // "@" at the start of a word, and no space typed since.
    bool mention = at >= 0 && (at == 0 || !word_character(before[at - 1])) && std::ranges::none_of(QStringView { before }.sliced(at + 1), [](QChar c) { return c.isSpace(); });

    if (!mention) {
        return false;
    }

    if (cursor.hasSelection()) {
        hide_completions();
        return true;
    }

    QString query = before.mid(at + 1);

    // Display names first, then usernames; prefixes before the rest.
    struct Ranked {
        int rank;
        const Suggestion* member;
    };

    std::vector<Ranked> ranked;

    for (const Suggestion& member : suggestions_) {
        bool has_username = !member.username.isEmpty();
        int rank = -1;

        if (member.name.startsWith(query, Qt::CaseInsensitive)) {
            rank = 0;
        } else if (has_username && member.username.startsWith(query, Qt::CaseInsensitive)) {
            rank = 1;
        } else if (member.name.contains(query, Qt::CaseInsensitive)) {
            rank = 2;
        } else if (has_username && member.username.contains(query, Qt::CaseInsensitive)) {
            rank = 3;
        }

        if (rank >= 0) {
            ranked.push_back({ rank, &member });
        }
    }

    std::ranges::stable_sort(ranked, [](const Ranked& a, const Ranked& b) {
        if (a.rank != b.rank) {
            return a.rank < b.rank;
        }

        return QString::compare(a.member->name, b.member->name, Qt::CaseInsensitive) < 0;
    });

    std::vector<Completion> entries;

    for (const Ranked& item : ranked) {
        if (static_cast<qsizetype>(entries.size()) == MAX_SUGGESTIONS) {
            break;
        }

        const Suggestion& member = *item.member;
        Completion entry;
        entry.value = member.name;
        entry.label = member.name;
        entry.detail = member.username == member.name ? QString { } : member.username;
        entry.key = member.id;
        entry.issuer = member.issuer;
        entry.avatar = member.avatar;
        entry.self = member.self;
        entries.push_back(std::move(entry));
    }

    if (entries.empty()) {
        hide_completions();
        return true;
    }

    show_completions(qtTrId("composer.members"), std::move(entries), true);

    return true;
}

void ComposeBox::update_shortcode_completion()
{
    QTextCursor cursor = this->cursor();
    bool typed_colon = std::exchange(colon_typed_, false);

    if (cursor.hasSelection()) {
        hide_completions();
        return;
    }

    std::optional<emoji::Typed> typed = emoji::typed_shortcode(QStringView { plain() }.first(cursor.position()), [this](const QString& name) { return emoji_ids_lower_.contains(name); });

    if (!typed) {
        hide_completions();
        return;
    }

    if (typed->closed) {
        hide_completions();

        if (typed_colon) {
            convert_shortcode();
        }

        return;
    }

    // Shorter names first: they are the nearer to what was typed.
    std::vector<Completion> entries;

    for (auto it = emoji_ids_.constBegin(); it != emoji_ids_.constEnd(); ++it) {
        if (!it.key().toLower().startsWith(typed->name)) {
            continue;
        }

        Completion completion;
        completion.value = it.key();
        completion.label = QStringLiteral(":%1:").arg(it.key());
        completion.key = it.value();
        completion.custom_hash = emoji_hashes_.value(it.value());
        completion.custom_animated = animated_emojis_.contains(it.value());
        entries.push_back(std::move(completion));
    }

    std::ranges::sort(entries, [](const Completion& a, const Completion& b) { return a.value.size() != b.value.size() ? a.value.size() < b.value.size() : a.value < b.value; });
    qsizetype custom_count = static_cast<qsizetype>(entries.size());

    for (const emoji::ShortcodeEntry& entry : emoji::shortcodes_starting_with(typed->name)) {
        Completion completion;
        completion.value = QString::fromUtf8(entry.shortcode.data(), static_cast<qsizetype>(entry.shortcode.size()));
        completion.label = QStringLiteral(":%1:").arg(completion.value);
        completion.emoji = emoji::find_shortcode(completion.value);

        if (completion.emoji != nullptr) {
            completion.detail = QString::fromUtf8(completion.emoji->name.data(), static_cast<qsizetype>(completion.emoji->name.size()));
        }

        entries.push_back(std::move(completion));
    }

    std::stable_sort(entries.begin() + custom_count, entries.end(), [](const Completion& a, const Completion& b) { return a.value.size() < b.value.size(); });

    if (entries.size() > MAX_SUGGESTIONS) {
        entries.resize(MAX_SUGGESTIONS);
    }

    if (entries.empty()) {
        hide_completions();
        return;
    }

    show_completions(qtTrId("composer.emoji_matching").arg(typed->name), std::move(entries), false);
}

void ComposeBox::show_completions(const QString& caption, std::vector<Completion> entries, bool mention)
{
    caption_ = caption;
    entries_ = std::move(entries);
    current_ = 0;
    completing_mention_ = mention;
    emit completions_changed();
}

void ComposeBox::hide_completions()
{
    if (entries_.empty() && !completing_mention_) {
        return;
    }

    completing_mention_ = false;
    entries_.clear();
    current_ = -1;
    emit completions_changed();
}

void ComposeBox::point_completion(int index)
{
    if (index >= 0 && index < static_cast<int>(entries_.size()) && index != current_) {
        current_ = index;
        emit completions_changed();
    }
}

void ComposeBox::pick_completion(int index)
{
    if (index < 0 || index >= static_cast<int>(entries_.size())) {
        hide_completions();
        return;
    }

    Completion picked = entries_[static_cast<std::size_t>(index)];

    if (completing_mention_) {
        complete(picked.value, picked.key);
    } else if (!picked.custom_hash.isEmpty()) {
        complete_custom(picked.value);
    } else {
        complete_shortcode(picked.value);
    }

    hide_completions();
    emit focus_requested();
}

void ComposeBox::complete(const QString& name, const QString& id)
{
    QTextCursor cursor = this->cursor();
    QString before = cursor.block().text().left(cursor.positionInBlock());
    qsizetype at = before.lastIndexOf(u'@');

    if (at < 0) {
        return;
    }

    // Positions count UTF-16 units, like `at`; moving left would count whole characters.
    cursor.setPosition(cursor.block().position() + static_cast<int>(at), QTextCursor::KeepAnchor);
    cursor.insertText(QStringLiteral("@") + name + QStringLiteral(" "));
    apply(cursor);

    picked_.insert(name, id);
    wire_names_.reset();
}

void ComposeBox::complete_shortcode(const QString& name)
{
    const emoji::Emoji* found = emoji::find_shortcode(name);
    QTextCursor cursor = this->cursor();
    std::optional<emoji::Typed> typed = emoji::typed_shortcode(QStringView { plain() }.first(cursor.position()));

    if (found == nullptr || !typed || typed->closed) {
        return;
    }

    cursor.setPosition(static_cast<int>(typed->start), QTextCursor::KeepAnchor);
    cursor.insertText(emoji::text(*found));
    apply(cursor);
}

void ComposeBox::complete_custom(const QString& name)
{
    QTextCursor cursor = this->cursor();
    std::optional<emoji::Typed> typed = emoji::typed_shortcode(QStringView { plain() }.first(cursor.position()));

    if (!typed || typed->closed) {
        return;
    }

    cursor.setPosition(static_cast<int>(typed->start), QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    insert_emoji(cursor, emoji_ids_.value(name));
    cursor.insertText(QStringLiteral(" "), QTextCharFormat { });
    apply(cursor);
}

void ComposeBox::convert_shortcode()
{
    QTextCursor cursor = this->cursor();
    std::optional<emoji::Typed> typed = emoji::typed_shortcode(QStringView { plain() }.first(cursor.position()), [this](const QString& name) { return emoji_ids_lower_.contains(name); });

    if (!typed || !typed->closed) {
        return;
    }

    if (auto custom = emoji_ids_lower_.constFind(typed->name); custom != emoji_ids_lower_.constEnd()) {
        if (!emoji::in_code(QStringView { plain() }.first(typed->start))) {
            cursor.setPosition(static_cast<int>(typed->start), QTextCursor::KeepAnchor);
            cursor.removeSelectedText();
            insert_emoji(cursor, *custom);
            apply(cursor);
        }

        return;
    }

    if (const emoji::Emoji* found = emoji::find_shortcode(typed->name)) {
        cursor.setPosition(static_cast<int>(typed->start), QTextCursor::KeepAnchor);
        cursor.insertText(emoji::text(*found));
        apply(cursor);
    }
}

} // namespace binguschat::ui
