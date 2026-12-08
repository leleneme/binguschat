// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "settings_common.hpp"

#include "style.hpp"

#include <QFrame>
#include <QLabel>
#include <QLocale>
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
