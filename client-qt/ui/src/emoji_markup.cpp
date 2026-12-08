// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "emoji_markup.hpp"

#include "emoji.hpp"
#include "emoji_image.hpp"

namespace binguschat::ui {

EmojiMarkup::EmojiMarkup(QObject* parent)
    : QObject { parent }
{
}

QString EmojiMarkup::markup(const QString& text, int size)
{
    QString html = emoji::with_images(text.toHtmlEscaped(), size);
    return html.replace(QStringLiteral("src=\":/"), QStringLiteral("src=\"qrc:/"));
}

QString EmojiMarkup::source(const QString& text)
{
    auto match = emoji::match_at(text, 0);

    if (!match || match->length != text.size()) {
        return { };
    }

    QString path = emoji::resource_path(*match->emoji);
    return path.isEmpty() ? QString { } : QStringLiteral("qrc") + path;
}

} // namespace binguschat::ui
