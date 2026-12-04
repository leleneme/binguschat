// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "settings_common.hpp"

#include "style.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace binguschat::ui {

void InsetDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QStyleOptionViewItem inset = option;
    inset.rect.adjust(12, 1, -8, -1);
    QStyledItemDelegate::paint(painter, inset, index);
}

QLabel* plain_label(const QString& text, QWidget* parent)
{
    auto* label = new QLabel { text, parent };
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}

QLabel* muted_label(const QString& text, QWidget* parent)
{
    QLabel* label = plain_label(text, parent);
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

QLabel* heading(const QString& text, QWidget* parent, double scale)
{
    QLabel* label = plain_label(text, parent);
    QFont font = label->font();
    font = bold_font(font);
    font = scaled_font(font, scale);
    label->setFont(font);
    return label;
}

QLabel* caption(const QString& text, QWidget* parent)
{
    QLabel* label = muted_label(text.toUpper(), parent);
    QFont font = label->font();
    font = bold_font(font);
    font = scaled_font(font, 0.85);
    label->setFont(font);
    return label;
}

LinkLabel::LinkLabel(const QString& text, QWidget* parent)
    : QLabel { text, parent }
{
    setTextFormat(Qt::PlainText);
    setForegroundRole(QPalette::PlaceholderText);
    setCursor(Qt::PointingHandCursor);

    QFont link_font = font();
    link_font.setUnderline(true);
    setFont(link_font);
}

void LinkLabel::mouseReleaseEvent(QMouseEvent* event)
{
    QLabel::mouseReleaseEvent(event);

    if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) {
        emit clicked();
    }
}

QFrame* rule(QWidget* parent)
{
    auto* line = new QFrame { parent };
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    return line;
}

QWidget* titled_page(const QString& title, QWidget* content, QWidget* parent)
{
    auto* scroll = new QScrollArea { parent };
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto* inner = new QWidget { scroll };
    auto* layout = new QVBoxLayout { inner };
    layout->setContentsMargins(40, 24, 40, 32);
    layout->setSpacing(16);
    layout->addWidget(heading(title, inner, 1.4));
    layout->addWidget(content);
    layout->addStretch();

    scroll->setWidget(inner);
    return scroll;
}

QWidget* detail_row(const QString& name, QLabel* value, std::initializer_list<QPushButton*> buttons, QWidget* parent)
{
    auto* row = new QWidget { parent };
    auto* text = new QVBoxLayout;
    text->setSpacing(2);
    text->addWidget(caption(name, row));
    text->addWidget(value);

    auto* layout = new QHBoxLayout { row };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(text, 1);

    for (QPushButton* button : buttons) {
        button->setParent(row);
        layout->addWidget(button, 0, Qt::AlignVCenter);
    }

    return row;
}

QString date_text(const QDateTime& time)
{
    return QLocale {}.toString(time.toLocalTime(), QLocale::ShortFormat);
}

std::optional<QMessageBox::StandardButton> ask(QWidget* parent, const QString& title, const QString& text,
    QMessageBox::StandardButtons buttons, QMessageBox::StandardButton default_button)
{
    Child box { new QMessageBox { QMessageBox::Question, title, text, buttons, parent } };
    box->setDefaultButton(default_button);

    std::optional<int> answer = box.exec();

    if (!answer) {
        return std::nullopt;
    }

    return static_cast<QMessageBox::StandardButton>(*answer);
}

} // namespace binguschat::ui
