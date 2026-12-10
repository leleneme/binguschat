// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "composer.hpp"

#include "compose_box.hpp"
#include "emoji_panel.hpp"
#include "image_preview.hpp"
#include "quick.hpp"
#include "style.hpp"

#include <QFileDialog>
#include <QFileInfo>
#include <QKeyEvent>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickWidget>
#include <QVBoxLayout>
#include <QtMath>

namespace binguschat::ui {

namespace {

    QQuickWidget* make_view(QWidget* parent, ComposeBox* box, const QString& name)
    {
        auto* view = new QQuickWidget { &quick_engine(), parent };
        view->setResizeMode(QQuickWidget::SizeRootObjectToView);
        view->setInitialProperties({ { QStringLiteral("box"), QVariant::fromValue(box) } });
        view->loadFromModule(QStringLiteral("Binguschat"), name);

        for (const QQmlError& error : view->errors()) {
            qWarning("%s", qPrintable(error.toString()));
        }

        return view;
    }

} // namespace

Composer::Composer(QWidget* parent)
    : QWidget { parent }
    , box_ { new ComposeBox { this } }
    , quick_ { nullptr }
{
    quick_ = make_view(this, box_, QStringLiteral("ComposeArea"));
    quick_->setClearColor(theme_tokens().content);
    quick_->setFocusPolicy(Qt::StrongFocus);
    quick_->installEventFilter(this);
    setFocusProxy(quick_);

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(quick_);

    // As tall as what the QML shows: the field grows with its text.
    if (QQuickItem* root = quick_->rootObject()) {
        auto fit = [this, root] { quick_->setFixedHeight(qCeil(root->implicitHeight())); };
        connect(root, &QQuickItem::implicitHeightChanged, this, fit);
        fit();
    }

    connect(box_, &ComposeBox::send_requested, this, &Composer::send_requested);
    connect(box_, &ComposeBox::edit_requested, this, &Composer::edit_requested);
    connect(box_, &ComposeBox::edit_last_requested, this, &Composer::edit_last_requested);
    connect(box_, &ComposeBox::draft_changed, this, &Composer::draft_changed);
    connect(box_, &ComposeBox::notice, this, &Composer::notice);
    connect(box_, &ComposeBox::completions_changed, this, &Composer::update_completions);
    connect(box_, &ComposeBox::emoji_requested, this, &Composer::open_emoji_panel);
    connect(box_, &ComposeBox::focus_requested, this, [this] { quick_->setFocus(); });

    connect(box_, &ComposeBox::field_changed, this, [this] {
        emit field_height_changed(field_height());
        place_completions();
    });

    connect(box_, &ComposeBox::attach_requested, this, [this] {
        QStringList paths = QFileDialog::getOpenFileNames(this, tr("Attach Files"));
        box_->add_files(paths);
        quick_->setFocus();
    });

    connect(box_, &ComposeBox::file_view_requested, this, [this](const QString& path) {
        emit picture_requested({ { }, QFileInfo { path }.fileName(), path, preview_image_size(path), { } });
    });
}

// The views go before the box they show.
Composer::~Composer()
{
    delete completions_;
    delete quick_;
}

void Composer::set_channel(const GuildStatePtr& state, const QString& channel_id)
{
    box_->set_channel(state, channel_id);
}

QWidget* Composer::editor() const noexcept
{
    return quick_;
}

void Composer::focus_editor()
{
    quick_->setFocus();
    emit box_->focus_requested();
}

bool Composer::can_send() const noexcept
{
    return box_->can_send();
}

void Composer::set_avatars(AvatarStore* avatars)
{
    box_->set_avatars(avatars);
}

void Composer::set_self_avatar(const QString& file)
{
    box_->set_self_avatar(file);
}

QWidget* Composer::completions() const noexcept
{
    return completions_;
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

QStringList Composer::dropped_files(const QMimeData* data)
{
    return ComposeBox::local_files(data);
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

bool Composer::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == quick_ && event->type() == QEvent::FocusOut) {
        box_->hide_completions();
    }

    if (completions_ != nullptr && completions_->isVisible() && watched == completions_window_
        && (event->type() == QEvent::Resize || event->type() == QEvent::Move)) {
        place_completions();
    }

    // Tab picks the suggestion highlighted, or moves on to the next widget.
    if (watched == quick_ && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);

        if ((key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab) && !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
            bool forward = key->key() == Qt::Key_Tab && !(key->modifiers() & Qt::ShiftModifier);

            if (!(forward && box_->tab())) {
                focusNextPrevChild(forward);
            }

            return true;
        }
    }

    return QWidget::eventFilter(watched, event);
}

void Composer::hideEvent(QHideEvent* event)
{
    box_->hide_completions();
    QWidget::hideEvent(event);
}

// Drawn inside the window, over the messages, so the text box keeps the keyboard.
void Composer::update_completions()
{
    if (!box_->completing()) {
        if (completions_ != nullptr) {
            completions_->hide();
        }

        return;
    }

    QWidget* top = window();

    if (completions_ == nullptr) {
        completions_ = make_view(top, box_, QStringLiteral("CompletionList"));
        completions_->setObjectName("completions");
        completions_->setFocusPolicy(Qt::NoFocus);
        completions_->setAttribute(Qt::WA_AlwaysStackOnTop);
        completions_->setClearColor(Qt::transparent);

        if (QQuickItem* root = completions_->rootObject()) {
            connect(root, &QQuickItem::implicitHeightChanged, this, &Composer::place_completions);
        }
    }

    if (completions_window_ != top) {
        if (completions_window_ != nullptr) {
            completions_window_->removeEventFilter(this);
        }

        completions_->setParent(top);
        completions_window_ = top;
        top->installEventFilter(this);
    }

    place_completions();
    completions_->show();
    completions_->raise();
}

void Composer::place_completions()
{
    if (completions_ == nullptr || completions_window_ == nullptr || !isVisible()) {
        return;
    }

    QRectF field = box_->field_rect();
    QPoint origin = quick_->mapTo(completions_window_, field.topLeft().toPoint());
    int height = completions_->rootObject() != nullptr ? qCeil(completions_->rootObject()->implicitHeight()) : 0;

    completions_->setGeometry(origin.x(), origin.y() - height, qCeil(field.width()), height);
}

void Composer::open_emoji_panel()
{
    if (emoji_panel_ == nullptr) {
        emoji_panel_ = new EmojiPanel { this };

        connect(emoji_panel_, &EmojiPanel::chosen, this, [this](const QString& text, bool keep_open) {
            box_->insert(text);

            if (!keep_open) {
                quick_->setFocus();
            }
        });
    }

    QRectF field = box_->field_rect();
    emoji_panel_->open_at(quick_->mapToGlobal(QPoint { qCeil(field.right()) - emoji_panel_->width(), qFloor(field.top()) }));
}

} // namespace binguschat::ui
