// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "message_view.hpp"

#include "message_list.hpp"
#include "message_model.hpp"
#include "quick.hpp"
#include "style.hpp"

#include <QDesktopServices>
#include <QKeyEvent>
#include <QWheelEvent>
#include <QLocale>
#include <QMessageBox>
#include <QQuickWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace binguschat::ui {

MessageView::MessageView(QWidget* parent)
    : MessageView { QStringLiteral("MessageStage"), nullptr, parent }
{
}

MessageView::MessageView(const QString& component, QObject* panel, QWidget* parent)
    : QWidget { parent }
    , list_ { new MessageList { this, panel != nullptr } }
    , quick_ { new QQuickWidget { &quick_engine(), this } }
{
    QVariantMap properties { { QStringLiteral("list"), QVariant::fromValue(list_) } };

    if (panel != nullptr) {
        properties.insert(QStringLiteral("panel"), QVariant::fromValue(panel));
    }

    quick_->setResizeMode(QQuickWidget::SizeRootObjectToView);
    quick_->setClearColor(panel != nullptr ? QColor { Qt::transparent } : theme_tokens().content);
    quick_->setFocusPolicy(Qt::StrongFocus);
    quick_->setInitialProperties(properties);
    quick_->loadFromModule(QStringLiteral("Binguschat"), component);

    for (const QQmlError& error : quick_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    setFocusProxy(quick_);
    quick_->installEventFilter(this);

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(quick_);

    auto global = [this](QPointF point) { return quick_->mapToGlobal(point.toPoint()); };

    connect(list_, &MessageList::older_requested, this, &MessageView::older_requested);
    connect(list_, &MessageList::newer_requested, this, &MessageView::newer_requested);
    connect(list_, &MessageList::latest_requested, this, &MessageView::latest_requested);
    connect(list_, &MessageList::attachment_clicked, this, &MessageView::attachment_clicked);
    connect(list_, &MessageList::author_opened, this, &MessageView::author_opened);
    connect(list_, &MessageList::reply_clicked, this, &MessageView::reply_clicked);
    connect(list_, &MessageList::pins_requested, this, &MessageView::pins_requested);
    connect(list_, &MessageList::reaction_clicked, this, &MessageView::reaction_clicked);
    connect(list_, &MessageList::link_opened, this, &MessageView::open_link);
    connect(list_, &MessageList::chosen, this, &MessageView::message_chosen);

    connect(list_, &MessageList::author_clicked, this, [this, global](const QString& member_id, QPointF point) {
        emit author_clicked(member_id, global(point));
    });

    connect(list_, &MessageList::add_reaction_clicked, this, [this, global](const QString& message_id, QPointF point) {
        emit add_reaction_clicked(message_id, global(point));
    });

    connect(list_, &MessageList::menu_requested, this, [this, global](const QString& key, const QString& link, QPointF point) {
        emit menu_requested(key, link, global(point));
    });

    connect(list_, &MessageList::picture_clicked, this, [this](const QString& key, int attachment) {
        int index = list_->model()->find(key);

        if (index < 0) {
            return;
        }

        const MessageRow& row = list_->model()->row(index);
        const AttachmentRow& file = row.attachments.at(attachment);
        QString caption = QStringLiteral("%1  ·  %2").arg(row.author, QLocale().toString(row.at, QLocale::ShortFormat));

        emit picture_clicked({ file.id, file.filename, file.local_file, file.image, caption });
    });
}

MessageView::~MessageView()
{
    // The view's items let go of the list before it goes.
    delete quick_;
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
    list_->model()->set_avatars(avatars);
}

void MessageView::set_previews(AttachmentPreviews* previews)
{
    previews_ = previews;
    list_->model()->set_previews(previews);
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

bool MessageView::eventFilter(QObject* watched, QEvent* event)
{
    // A wheel notch scrolls by lines, a touchpad by its own distance. Only touchpads report a phase:
    // a wheel's pixels are too few to scroll by.
    if (watched == quick_ && event->type() == QEvent::Wheel) {
        auto* wheel = static_cast<QWheelEvent*>(event);
        bool gesture = wheel->phase() != Qt::NoScrollPhase && !wheel->pixelDelta().isNull();

        emit list_->wheeled(gesture ? 0 : wheel->angleDelta().y() / 120.0, gesture ? wheel->pixelDelta().y() : 0);
        return true;
    }

    if (watched == quick_ && event->type() == QEvent::FocusIn) {
        Qt::FocusReason reason = static_cast<QFocusEvent*>(event)->reason();

        // After the scene has the focus too, so the message can take it.
        if (reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason) {
            QMetaObject::invokeMethod(list_, &MessageList::focus_entered, Qt::QueuedConnection);
        }
    }

    // The focused message's controls take Tab first, then the next widget does.
    if (watched == quick_ && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);

        if ((key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab) && !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
            bool forward = key->key() == Qt::Key_Tab && !(key->modifiers() & Qt::ShiftModifier);

            if (!list_->tab(forward)) {
                focusNextPrevChild(forward);
            }

            return true;
        }
    }

    return QWidget::eventFilter(watched, event);
}

void MessageView::open_link(const QString& url, bool masked)
{
    if (masked) {
        QMessageBox box { QMessageBox::Question, tr("Open Link"), tr("Open %1?").arg(url), QMessageBox::Open | QMessageBox::Cancel, this };
        box.setTextFormat(Qt::PlainText);
        box.setDefaultButton(QMessageBox::Cancel);

        if (box.exec() != QMessageBox::Open) {
            return;
        }
    }

    QDesktopServices::openUrl(QUrl { url });
}

} // namespace binguschat::ui
