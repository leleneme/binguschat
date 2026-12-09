// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "settings_common.hpp"

#include <QLabel>
#include <QLocale>

namespace binguschat::ui {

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
