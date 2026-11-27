// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "profile_window.hpp"
#include "style.hpp"

#include "avatar.hpp"
#include "emoji_image.hpp"
#include "guild_settings_common.hpp"
#include "message_model.hpp"
#include "profile_parts.hpp"

#include <QClipboard>
#include <QDateTime>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace binguschat::ui {

namespace {

    constexpr int WINDOW_WIDTH = 400;
    constexpr int AVATAR_SIDE = 104;
    constexpr int MARGIN = 20;

    QFrame* divider(QWidget* parent)
    {
        auto* line = new QFrame { parent };
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Plain);
        line->setForegroundRole(QPalette::Mid);
        return line;
    }

} // namespace

ProfileWindow::ProfileWindow(Bridge& bridge, const GuildStatePtr& state, const QString& member_id, AvatarStore& avatars,
    const QString& own_picture, QWidget* parent)
    : QDialog { parent }
    , bridge_ { bridge }
    , avatars_ { avatars }
    , key_ { member_id }
    , own_picture_ { own_picture }
{
    setAttribute(Qt::WA_DeleteOnClose);
    setModal(false);
    setSizeGripEnabled(false);
    setFixedWidth(WINDOW_WIDTH);

    const core::Member* member = state ? find_member(*state, member_id.toStdString()) : nullptr;

    if (member == nullptr) {
        return;
    }

    name_ = member_name(*member);
    user_id_ = QString::fromStdString(member->subject);
    issuer_ = QString::fromStdString(member->issuer);
    avatar_url_ = member->avatar ? QString::fromStdString(*member->avatar) : QString { };
    owner_ = member->is_owner;
    setWindowTitle(tr("%1’s Profile").arg(name_));

    QFont base = font();
    QFont small = scaled_font(base, 0.85);

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN);
    layout->setSpacing(6);

    auto* header = new QHBoxLayout;
    header->setSpacing(16);

    avatar_ = new AvatarWidget { AVATAR_SIDE, this };
    header->addWidget(avatar_, 0, Qt::AlignTop);

    auto* names = new QVBoxLayout;
    names->setSpacing(2);
    names->addStretch();

    name_label_ = profile_label(name_, this, scaled_font(bold_font(base), 1.5));
    names->addWidget(name_label_);

    identity_label_ = profile_label({ }, this, base, QPalette::PlaceholderText);
    names->addWidget(identity_label_);

    QString host = QUrl { issuer_ }.host();
    names->addSpacing(4);
    names->addWidget(profile_label(tr("Account on %1").arg(host.isEmpty() ? issuer_ : host), this, small, QPalette::PlaceholderText));
    names->addStretch();

    header->addLayout(names, 1);
    layout->addLayout(header);

    about_title_ = profile_label(tr("About Me").toUpper(), this, bold_font(small), QPalette::PlaceholderText);
    about_label_ = profile_label({ }, this, base);

    layout->addSpacing(8);
    layout->addWidget(about_title_);
    layout->addWidget(about_label_);

    auto text = [](const std::optional<std::string>& value) { return QString::fromStdString(value.value_or("")); };
    show_profile(text(member->username), text(member->display_name), text(member->bio));

    std::vector<const core::Role*> roles;

    for (const core::Role& role : state->roles) {
        if (!role.is_everyone && std::ranges::contains(member->role_ids, role.id)) {
            roles.push_back(&role);
        }
    }

    layout->addSpacing(8);
    layout->addWidget(divider(this));
    layout->addSpacing(4);

    if (!roles.empty()) {
        layout->addWidget(profile_label(tr("Roles").toUpper(), this, bold_font(small), QPalette::PlaceholderText));
        layout->addWidget(role_chips(roles, this));
        layout->addSpacing(8);
    }

    if (member->joined_at) {
        auto joined = QDateTime::fromMSecsSinceEpoch(member->joined_at->time_since_epoch().count());

        layout->addWidget(profile_label(tr("Member since").toUpper(), this, bold_font(small), QPalette::PlaceholderText));
        layout->addWidget(profile_label(QLocale { }.toString(joined.date(), QLocale::ShortFormat), this, base));
    }

    note_label_ = profile_label({ }, this, small, QPalette::PlaceholderText);
    note_label_->hide();
    layout->addSpacing(8);
    layout->addWidget(note_label_);

    layout->addSpacing(8);

    auto* buttons = new QHBoxLayout;

    auto* copy = new QPushButton { tr("Copy User ID"), this };
    copy->setAutoDefault(false);
    connect(copy, &QPushButton::clicked, this, [this] { QGuiApplication::clipboard()->setText(user_id_); });
    buttons->addWidget(copy);
    buttons->addStretch();

    auto* close_button = new QPushButton { tr("Close"), this };
    close_button->setDefault(true);
    connect(close_button, &QPushButton::clicked, this, &QWidget::close);
    buttons->addWidget(close_button);

    layout->addLayout(buttons);

    connect(&avatars_, &AvatarStore::changed, this, [this](const QString& url) {
        if (url == avatar_url_) {
            refresh_avatar();
        }
    });

    connect(&bridge_, &Bridge::profile_fetched, this, [this](quint64 request, const PublicProfileInfo& profile) {
        if (request != request_) {
            return;
        }

        avatar_url_ = profile.avatar;
        own_picture_.clear();
        name_ = profile.name();
        setWindowTitle(tr("%1’s Profile").arg(name_));
        show_profile(profile.username, profile.display_name, profile.bio);
        note_label_->hide();
        refresh_avatar();
        adjustSize();
    });

    connect(&bridge_, &Bridge::profile_failed, this, [this](quint64 request, bool not_found) {
        if (request == request_) {
            show_failure(not_found);
        }
    });

    refresh_avatar();
    request_ = bridge_.fetch_profile(issuer_, user_id_);
}

void ProfileWindow::show_profile(const QString& username, const QString& display_name, const QString& bio)
{
    QString shown = display_name.isEmpty() ? (username.isEmpty() ? name_ : username) : display_name;
    emoji::set_label_text(name_label_, shown);

    QStringList identity;

    if (!username.isEmpty()) {
        identity << QStringLiteral("@") + username;
    }

    if (owner_) {
        identity << tr("owner");
    }

    emoji::set_label_text(identity_label_, identity.join(QStringLiteral(" · ")));
    identity_label_->setVisible(!identity.isEmpty());

    emoji::set_label_text(about_label_, bio);
    about_label_->setVisible(!bio.isEmpty());
    about_title_->setVisible(!bio.isEmpty());
}

void ProfileWindow::show_failure(bool not_found)
{
    note_label_->setText(not_found ? tr("This account no longer exists on its ID server.")
                                   : tr("Showing what this guild last heard; the ID server could not be reached."));
    note_label_->show();
    adjustSize();
}

void ProfileWindow::refresh_avatar()
{
    if (avatar_ == nullptr) {
        return;
    }

    QString file = !own_picture_.isEmpty() ? own_picture_ : avatars_.file(issuer_, avatar_url_);

    if (file.isEmpty() && !avatar_url_.isEmpty() && avatar_->has_picture()) {
        return;
    }

    avatar_->set_avatar(file, name_, key_);
}

} // namespace binguschat::ui
