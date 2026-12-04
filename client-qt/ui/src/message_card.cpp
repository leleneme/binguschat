// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "message_card.hpp"

#include "avatar.hpp"
#include "emoji_image.hpp"
#include "guild_store.hpp"
#include "message_model.hpp"
#include "style.hpp"

#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QRegularExpression>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

namespace {

    constexpr int AVATAR_SIDE = 28;

    // Long messages show their start, so a page of results stays scannable.
    constexpr qsizetype MAX_SHOWN = 400;

    QString highlighted(const QString& text, const QRegularExpression& pattern)
    {
        QString shown = text.size() > MAX_SHOWN ? text.left(MAX_SHOWN) + QStringLiteral("…") : text;

        if (pattern.pattern().isEmpty()) {
            return shown.toHtmlEscaped().replace(u'\n', QStringLiteral("<br>"));
        }

        QString html;
        qsizetype from = 0;

        for (const auto& match : pattern.globalMatch(shown)) {
            if (match.capturedLength() == 0) {
                continue;
            }

            html += shown.mid(from, match.capturedStart() - from).toHtmlEscaped();
            html += QStringLiteral("<b>%1</b>").arg(match.captured().toHtmlEscaped());
            from = match.capturedEnd();
        }

        html += shown.mid(from).toHtmlEscaped();
        return html.replace(u'\n', QStringLiteral("<br>"));
    }

    QLabel* passive(QLabel* label)
    {
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        return label;
    }

} // namespace

QScrollArea* card_panel_layout(QWidget* panel, QLayout* head, int margin, QVBoxLayout*& list)
{
    auto* body = new QWidget;
    list = new QVBoxLayout { body };
    list->setContentsMargins(0, 0, 0, 0);
    list->setSpacing(0);

    auto* scroll = new QScrollArea { panel };
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(body);

    auto* line = new QFrame { panel };
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);

    auto* layout = new QVBoxLayout { panel };
    layout->setContentsMargins(margin, margin, margin, margin);
    layout->setSpacing(0);
    layout->addLayout(head);
    layout->addWidget(line);
    layout->addWidget(scroll, 1);

    return scroll;
}

QRegularExpression highlight_pattern(const QStringList& terms)
{
    QStringList escaped;

    for (const QString& term : terms) {
        escaped.push_back(QRegularExpression::escape(term));
    }

    return QRegularExpression { escaped.join(u'|'), QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption };
}

MessageCard::MessageCard(const FoundMessage& message, const GuildStatePtr& state, const QRegularExpression& highlight, AvatarStore& avatars, QWidget* parent)
    : QFrame { parent }
    , avatars_ { avatars }
{
    setCursor(Qt::PointingHandCursor);
    setObjectName("message_card");

    const core::Member* member = find_member(state.get(), message.author_id.toStdString());
    QString name = member ? member_name(*member) : tr("Unknown member");
    QColor color = role_color(state.get(), member);

    channel_id_ = message.channel_id;
    key_ = message.author_id;
    name_ = name;

    if (member != nullptr && member->avatar) {
        issuer_ = QString::fromStdString(member->issuer);
        avatar_url_ = QString::fromStdString(*member->avatar);
    }

    QString channel = tr("unknown channel");

    if (const core::Channel* found = find_channel(state.get(), message.channel_id)) {
        channel = QString::fromStdString(found->name);
    }

    avatar_ = new AvatarWidget { AVATAR_SIDE, this };
    refresh_avatar();

    auto* author = new QLabel { this };
    author->setFont(bold_font(author->font()));
    emoji::set_label_text(author, name);

    if (color.isValid()) {
        QPalette palette = author->palette();
        palette.setColor(QPalette::WindowText, color);
        author->setPalette(palette);
    }

    auto* where = new QLabel { QStringLiteral("#%1 · %2").arg(channel, QLocale().toString(message.at.toLocalTime(), QLocale::ShortFormat)), this };
    where->setTextFormat(Qt::PlainText);
    where->setForegroundRole(QPalette::PlaceholderText);

    auto* head = new QHBoxLayout;
    head->setSpacing(6);
    head->addWidget(passive(author));
    head->addWidget(passive(where), 1);

    auto* column = new QVBoxLayout;
    column->setSpacing(2);
    column->addLayout(head);

    QString text = readable_text(state.get(), message.content);

    if (!text.isEmpty()) {
        auto* body = new QLabel { this };
        body->setTextFormat(Qt::RichText);
        body->setText(emoji::with_images(highlighted(text, highlight), static_cast<int>(std::lround(QFontMetricsF { body->font() }.height()))));
        body->setWordWrap(true);
        column->addWidget(passive(body));
    }

    if (!message.attachments.isEmpty()) {
        auto* files = new QLabel { message.attachments.join(QStringLiteral(", ")), this };
        files->setTextFormat(Qt::PlainText);
        files->setWordWrap(true);
        files->setForegroundRole(QPalette::PlaceholderText);
        column->addWidget(passive(files));
    }

    auto* layout = new QHBoxLayout { this };
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(8);
    layout->addWidget(avatar_, 0, Qt::AlignTop);
    layout->addLayout(column, 1);

    connect(&avatars_, &AvatarStore::changed, this, [this](const QString& url) {
        if (url == avatar_url_) {
            refresh_avatar();
        }
    });
}

const QString& MessageCard::channel_id() const noexcept
{
    return channel_id_;
}

void MessageCard::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) {
        emit clicked();
    }

    QFrame::mouseReleaseEvent(event);
}

void MessageCard::enterEvent(QEnterEvent* event)
{
    hovered_ = true;
    update();
    QFrame::enterEvent(event);
}

void MessageCard::leaveEvent(QEvent* event)
{
    hovered_ = false;
    update();
    QFrame::leaveEvent(event);
}

void MessageCard::paintEvent(QPaintEvent* event)
{
    QColor ink = palette().color(QPalette::WindowText);
    QPainter painter { this };

    if (hovered_) {
        ink.setAlpha(20);
        painter.fillRect(rect(), ink);
    }

    ink.setAlpha(40);
    painter.setPen(ink);
    painter.drawLine(rect().bottomLeft(), rect().bottomRight());

    QFrame::paintEvent(event);
}

void MessageCard::refresh_avatar()
{
    avatar_->set_avatar(avatars_.file(issuer_, avatar_url_), name_, key_);
}

} // namespace binguschat::ui
