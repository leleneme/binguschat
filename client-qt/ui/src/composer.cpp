// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "composer.hpp"
#include "context_menu.hpp"
#include "emoji_panel.hpp"

#include "compose_box.hpp"
#include "image_preview.hpp"
#include "quick.hpp"
#include "style.hpp"

#include <QFileInfo>

#include <utility>

namespace binguschat::ui {

Composer::Composer(EmojiPicker& emoji, QObject* parent)
    : QObject { parent }
    , box_ { new ComposeBox { this } }
    , emoji_ { emoji }
{
    connect(box_, &ComposeBox::send_requested, this, &Composer::send_requested);
    connect(box_, &ComposeBox::edit_requested, this, &Composer::edit_requested);
    connect(box_, &ComposeBox::edit_last_requested, this, &Composer::edit_last_requested);
    connect(box_, &ComposeBox::draft_changed, this, &Composer::draft_changed);
    connect(box_, &ComposeBox::notice, this, &Composer::notice);
    connect(box_, &ComposeBox::emoji_requested, this, [this](QPointF corner) { open_emoji_panel(corner, false); });
    connect(box_, &ComposeBox::gifs_requested, this, [this](QPointF corner) { open_emoji_panel(corner, true); });
    connect(box_, &ComposeBox::field_changed, this, [this] { emit field_height_changed(field_height()); });

    connect(box_, &ComposeBox::attach_requested, this, [this] {
        FileRequest::ask(this, { .title = qtTrId("composer.attach_files"), .mode = QStringLiteral("open_many") }, [this](const QStringList& paths) {
            box_->add_files(paths);
            emit box_->focus_requested();
        });
    });

    connect(box_, &ComposeBox::file_view_requested, this, [this](const QString& path) {
        emit picture_requested({ { }, { }, QFileInfo { path }.fileName(), path, preview_image_size(path), { } });
    });
}

void Composer::set_channel(const GuildStatePtr& state, const QString& channel_id)
{
    state_ = state;
    box_->set_channel(state, channel_id);
}

void Composer::focus_editor()
{
    emit box_->focus_requested();
}

bool Composer::can_send() const noexcept
{
    return box_->can_send();
}

void Composer::set_avatars(AvatarStore* avatars)
{
    avatars_ = avatars;
    box_->set_avatars(avatars);
}

void Composer::set_self_avatar(const QString& file)
{
    box_->set_self_avatar(file);
}

QString Composer::text() const
{
    return box_->text();
}

void Composer::set_text(const QString& text)
{
    box_->set_text(text);
}

QString Composer::draft() const
{
    return box_->draft();
}

void Composer::set_draft(const QString& content)
{
    box_->set_draft(content);
}

QStringList Composer::files() const
{
    return box_->files();
}

void Composer::add_files(const QStringList& paths)
{
    box_->add_files(paths);
}

void Composer::set_paste_directory(const QString& directory)
{
    box_->set_paste_directory(directory);
}

void Composer::set_thumbnails(VideoThumbnails& thumbnails)
{
    box_->set_thumbnails(thumbnails);
}

void Composer::set_dropping(bool dropping)
{
    box_->set_dropping(dropping);
}

void Composer::clear_files()
{
    box_->clear_files();
}

void Composer::start_edit(const QString& message_id, const QString& content, int revision)
{
    box_->start_edit(message_id, content, revision);
}

void Composer::cancel_edit()
{
    box_->cancel_edit();
}

bool Composer::editing() const noexcept
{
    return box_->editing();
}

QString Composer::editing_id() const
{
    return box_->editing_id();
}

void Composer::start_reply(const QString& message_id, const QString& author, const QColor& author_color)
{
    box_->start_reply(message_id, author, author_color);
}

void Composer::cancel_reply()
{
    box_->cancel_reply();
}

QString Composer::reply_id() const
{
    return box_->reply_id();
}

int Composer::field_height() const
{
    return box_->field_height();
}

void Composer::set_bottom_margin(int margin)
{
    box_->set_bottom_margin(margin);
}

void Composer::set_typing(const QString& typing)
{
    box_->set_typing(typing);
}

QString Composer::typing() const
{
    return box_->typing();
}

QString Composer::to_wire(const QString& text) const
{
    return box_->to_wire(text);
}

QString Composer::from_wire(const QString& content)
{
    return box_->from_wire(content);
}

void Composer::open_emoji_panel(QPointF corner, bool at_gifs)
{
    auto insert = [this](const QString& text, bool keep_open) {
        box_->insert(text);

        if (!keep_open) {
            emit box_->focus_requested();
        }
    };

    EmojiPicker::GifChosen send_gif;

    // A message being edited takes emoji, but a GIF is a message of its own.
    if (!box_->editing()) {
        send_gif = [this](const GifInfo& gif) {
            if (gif.file.isEmpty()) {
                box_->send_alone(gif.url);
            } else {
                box_->send_alone({ }, { gif.file });
            }

            emit box_->focus_requested();
        };
    }

    emoji_.open(corner, true, this, CustomEmojis::of(state_, avatars_), std::move(insert), std::move(send_gif), at_gifs);
}

} // namespace binguschat::ui
