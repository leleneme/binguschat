// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "profile_card.hpp"
#include "style.hpp"

#include "avatar.hpp"
#include "emoji_image.hpp"
#include "guild_settings_common.hpp"
#include "message_model.hpp"
#include "profile_parts.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

namespace {

    constexpr int CARD_WIDTH = 300;
    constexpr int AVATAR_SIDE = 72;
    constexpr int MARGIN = 16;

} // namespace

ProfileCard::ProfileCard(const GuildStatePtr& state, const QString& member_id, AvatarStore& avatars, const QString& own_picture, QWidget* parent)
    : QFrame { parent, Qt::Popup | Qt::FramelessWindowHint }
    , own_picture_ { own_picture }
    , avatars_ { avatars }
{
    setAttribute(Qt::WA_DeleteOnClose);
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Window);
    setFixedWidth(CARD_WIDTH);

    const core::Member* member = state ? find_member(*state, member_id.toStdString()) : nullptr;

    if (member == nullptr) {
        return;
    }

    name_ = member_name(*member);
    user_id_ = QString::fromStdString(member->subject);
    issuer_ = QString::fromStdString(member->issuer);
    avatar_url_ = member->avatar ? QString::fromStdString(*member->avatar) : QString { };
    key_ = member_id;

    QFont base = font();
    QFont small = scaled_font(base, 0.85);

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN);
    layout->setSpacing(4);

    avatar_ = new AvatarWidget { AVATAR_SIDE, this };
    layout->addWidget(avatar_, 0, Qt::AlignLeft);
    layout->addSpacing(4);

    layout->addWidget(profile_label(name_, this, scaled_font(bold_font(base), 1.35)));

    QStringList identity;

    if (member->username && !member->username->empty()) {
        identity << QStringLiteral("@") + QString::fromStdString(*member->username);
    }

    if (member->is_owner) {
        identity << tr("owner");
    }

    if (!identity.isEmpty()) {
        layout->addWidget(profile_label(identity.join(QStringLiteral(" · ")), this, base, QPalette::PlaceholderText));
    }

    QString host = QUrl { issuer_ }.host();
    layout->addWidget(profile_label(host.isEmpty() ? issuer_ : host, this, small, QPalette::PlaceholderText));

    if (member->bio && !member->bio->empty()) {
        layout->addSpacing(8);
        layout->addWidget(profile_label(tr("About Me").toUpper(), this, bold_font(small), QPalette::PlaceholderText));
        layout->addWidget(profile_label(QString::fromStdString(*member->bio), this, base));
    }

    std::vector<const core::Role*> roles;

    for (const core::Role& role : state->roles) {
        if (!role.is_everyone && std::ranges::contains(member->role_ids, role.id)) {
            roles.push_back(&role);
        }
    }

    if (!roles.empty()) {
        layout->addSpacing(8);
        layout->addWidget(profile_label(tr("Roles").toUpper(), this, bold_font(small), QPalette::PlaceholderText));

        layout->addWidget(role_chips(roles, this));
    }

    if (member->joined_at) {
        auto joined = QDateTime::fromMSecsSinceEpoch(member->joined_at->time_since_epoch().count());

        layout->addSpacing(8);
        layout->addWidget(profile_label(tr("Member since").toUpper(), this, bold_font(small), QPalette::PlaceholderText));
        layout->addWidget(profile_label(QLocale { }.toString(joined.date(), QLocale::ShortFormat), this, base));
    }

    layout->addSpacing(8);

    auto* buttons = new QHBoxLayout;

    auto* view = new QPushButton { tr("View Profile"), this };
    view->setFlat(true);
    view->setCursor(Qt::PointingHandCursor);
    view->setFocusPolicy(Qt::NoFocus);
    connect(view, &QPushButton::clicked, this, [this] {
        emit profile_requested(key_);
        close();
    });
    buttons->addWidget(view);

    auto* copy = new QPushButton { tr("Copy User ID"), this };
    copy->setFlat(true);
    copy->setCursor(Qt::PointingHandCursor);
    copy->setFocusPolicy(Qt::NoFocus);
    connect(copy, &QPushButton::clicked, this, [this] {
        QGuiApplication::clipboard()->setText(user_id_);
        close();
    });
    buttons->addWidget(copy);
    buttons->addStretch();

    layout->addLayout(buttons);

    connect(&avatars_, &AvatarStore::changed, this, [this](const QString& url) {
        if (url == avatar_url_) {
            refresh_avatar();
        }
    });

    refresh_avatar();
}

const QString& ProfileCard::user_id() const noexcept
{
    return user_id_;
}

void ProfileCard::refresh_avatar()
{
    if (avatar_ == nullptr) {
        return;
    }

    QString file = !own_picture_.isEmpty() ? own_picture_ : avatars_.file(issuer_, avatar_url_);
    avatar_->set_avatar(file, name_, key_);
}

void ProfileCard::popup(QPoint anchor, bool left)
{
    adjustSize();

    constexpr int GAP = 6;
    QPoint corner { left ? anchor.x() - width() - GAP : anchor.x() + GAP, anchor.y() };

    if (const QScreen* screen = QGuiApplication::screenAt(anchor)) {
        QRect available = screen->availableGeometry();
        corner.setX(std::clamp(corner.x(), available.left(), std::max(available.left(), available.right() - width() + 1)));
        corner.setY(std::clamp(corner.y(), available.top(), std::max(available.top(), available.bottom() - height() + 1)));
    }

    move(corner);
    show();
}

} // namespace binguschat::ui
