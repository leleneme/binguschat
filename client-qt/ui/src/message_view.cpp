// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "message_view.hpp"
#include "avatar.hpp"
#include "context_menu.hpp"

#include "message_list.hpp"
#include "message_model.hpp"
#include "quick.hpp"
#include "style.hpp"

#include <QDesktopServices>
#include <QLocale>
#include <QUrl>

#include <utility>

namespace binguschat::ui {

MessageView::MessageView(ToScreen to_screen, bool browsing, QObject* parent)
    : QObject { parent }
    , list_ { new MessageList { this, browsing } }
    , to_screen_ { std::move(to_screen) }
{
    connect(list_, &MessageList::older_requested, this, &MessageView::older_requested);
    connect(list_, &MessageList::newer_requested, this, &MessageView::newer_requested);
    connect(list_, &MessageList::latest_requested, this, &MessageView::latest_requested);
    connect(list_, &MessageList::attachment_clicked, this, &MessageView::attachment_clicked);
    connect(list_, &MessageList::video_clicked, this, &MessageView::video_clicked);
    connect(list_, &MessageList::author_opened, this, &MessageView::author_opened);
    connect(list_, &MessageList::reply_clicked, this, &MessageView::reply_clicked);
    connect(list_, &MessageList::pins_requested, this, &MessageView::pins_requested);
    connect(list_, &MessageList::reaction_clicked, this, &MessageView::reaction_clicked);
    connect(list_, &MessageList::link_opened, this, &MessageView::open_link);
    connect(list_, &MessageList::chosen, this, &MessageView::message_chosen);

    connect(list_, &MessageList::author_clicked, this, [this](const QString& member_id, QPointF point) {
        emit author_clicked(member_id, to_screen_(point));
    });

    connect(list_, &MessageList::add_reaction_clicked, this, &MessageView::add_reaction_clicked);

    connect(list_, &MessageList::menu_requested, this, [this](const QString& key, const QString& link, QPointF point) {
        emit menu_requested(key, link, to_screen_(point));
    });

    connect(list_, &MessageList::picture_clicked, this, [this](const QString& key, int attachment) {
        int index = list_->model()->find(key);

        if (index < 0) {
            return;
        }

        const MessageRow& row = list_->model()->row(index);
        const AttachmentRow& file = row.attachments.at(attachment);
        QString caption = QStringLiteral("%1  ·  %2").arg(row.author, QLocale().toString(row.at, QLocale::ShortFormat));
        emit picture_clicked({ file.id, file.hash, file.filename, file.local_file, file.image, caption });
    });
}

MessageModel* MessageView::messages() const noexcept
{
    return list_->model();
}

void MessageView::clear_messages()
{
    list_->clear();
}

void MessageView::set_guild(const GuildStatePtr& state)
{
    list_->model()->set_guild(state);
}

void MessageView::set_messages(const ChannelMessagesPtr& messages, const QString& reveal)
{
    list_->set_messages(messages, reveal);
}

void MessageView::set_found(const QList<FoundMessage>& messages, bool more, const QRegularExpression& highlight)
{
    list_->set_found(messages, more, highlight);
}

void MessageView::reveal(const QString& key)
{
    list_->reveal(key);
}

void MessageView::select(const QString& key)
{
    list_->select(key);
}

void MessageView::set_self_avatar(const QString& file)
{
    list_->model()->set_self_avatar(file);
}

void MessageView::set_avatars(AvatarStore* avatars)
{
    MessageModel* model = list_->model();
    model->set_avatars(avatars);

    list_->set_custom_image([model](const QString& id, int size, qreal ratio, QQuickPaintedItem* viewer, const QRectF& area) {
        return model->custom_emoji_image(id, size, ratio, viewer, area);
    });
    connect(avatars, &AvatarStore::emoji_changed, list_, &MessageList::custom_images_changed);
}

void MessageView::set_previews(AttachmentPreviews* previews)
{
    previews_ = previews;
    list_->model()->set_previews(previews);
}

void MessageView::set_links(LinkedImages* links)
{
    list_->set_links(links);
}

void MessageView::set_video(VideoPlayer* video)
{
    list_->set_video(video);
}

void MessageView::set_status(const QString& status, bool failed)
{
    list_->set_status(status, failed);
}

QString MessageView::status() const
{
    return list_->status();
}

void MessageView::scroll_to_bottom()
{
    list_->scroll_to_bottom();
}

QString MessageView::plain_text(const MessageRow& row)
{
    return MessageList::plain_text(row);
}

QString MessageView::selected_text() const
{
    return list_->selected_text();
}

bool MessageView::has_text_selection() const noexcept
{
    return list_->has_selection();
}

void MessageView::clear_text_selection()
{
    list_->clear_selection();
}

void MessageView::open_link(const QString& url, bool masked)
{
    if (!masked) {
        QDesktopServices::openUrl(QUrl { url });
        return;
    }

    Question::ask(this, qtTrId("message.open_link"), qtTrId("message.open_question").arg(url), qtTrId("message.open_confirm"), false, [url] { QDesktopServices::openUrl(QUrl { url }); });
}

} // namespace binguschat::ui
