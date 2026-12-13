// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "formatted_text.hpp"

#include "emoji_animator.hpp"

#include <QPainter>

namespace binguschat::ui {

FormattedText::FormattedText(QQuickItem* parent)
    : QQuickPaintedItem { parent }
{
    setAntialiasing(true);
}

MessageList* FormattedText::list() const
{
    return list_;
}

void FormattedText::set_list(MessageList* list)
{
    if (list == list_) {
        return;
    }

    if (list_) {
        disconnect(list_, nullptr, this, nullptr);
    }

    list_ = list;

    if (list_) {
        connect(list_, &MessageList::texts_changed, this, &FormattedText::relayout);
        connect(list_, &MessageList::selection_changed, this, [this] { update(); });
        connect(list_, &MessageList::pictures_changed, this, [this] { update(); });
    }

    relayout();
    emit list_changed();
}

QString FormattedText::key() const
{
    return key_;
}

void FormattedText::set_key(const QString& key)
{
    if (key != key_) {
        key_ = key;
        relayout();
        emit key_changed();
    }
}

quint64 FormattedText::version() const noexcept
{
    return version_;
}

void FormattedText::set_version(quint64 version)
{
    if (version != version_) {
        version_ = version;
        relayout();
        emit version_changed();
    }
}

bool FormattedText::quiet() const noexcept
{
    return quiet_;
}

void FormattedText::set_quiet(bool quiet)
{
    if (quiet != quiet_) {
        quiet_ = quiet;
        update();
        emit quiet_changed();
    }
}

void FormattedText::relayout()
{
    std::shared_ptr<const MessageText> text = list_ && !key_.isEmpty() ? list_->text_of(key_) : nullptr;

    setImplicitWidth(list_ ? list_->text_width() : 0);
    setImplicitHeight(text ? text->height() : 0);
    update();
}

void FormattedText::paint(QPainter* painter)
{
    MessageList* list = list_.data();

    if (list == nullptr || key_.isEmpty()) {
        return;
    }

    std::shared_ptr<const MessageText> text = list->text_of(key_);

    if (!text) {
        return;
    }

    EmojiAnimator::instance().begin_paint(this);

    painter->setRenderHint(QPainter::Antialiasing);
    text->paint(*painter, { 0, 0 }, quiet_ ? list->quiet_color() : list->text_color(), list->selection_of(key_), this);
}

} // namespace binguschat::ui
