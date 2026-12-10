// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "profile_view.hpp"

#include "avatar.hpp"
#include "guild_settings_common.hpp"
#include "message_model.hpp"
#include "quick.hpp"
#include "style.hpp"

#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QLocale>
#include <QQmlError>
#include <QUrl>

#include <algorithm>

namespace binguschat::ui {

namespace {


} // namespace

ProfileView::ProfileView(const GuildStatePtr& state, const QString& member_id, AvatarStore& avatars, const QString& own_picture, Bridge* bridge,
    QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , avatars_ { avatars }
    , key_ { member_id }
    , own_picture_ { own_picture }
{
    const core::Member* member = find_member(state.get(), member_id.toStdString());

    if (member == nullptr) {
        return;
    }

    valid_ = true;
    fallback_name_ = member_name(*member);
    user_id_ = QString::fromStdString(member->subject);
    issuer_ = QString::fromStdString(member->issuer);
    avatar_url_ = QString::fromStdString(member->avatar.value_or(""));
    username_ = QString::fromStdString(member->username.value_or(""));
    display_name_ = QString::fromStdString(member->display_name.value_or(""));
    bio_ = QString::fromStdString(member->bio.value_or(""));
    owner_ = member->is_owner;

    QString host = QUrl { issuer_ }.host();
    host_ = host.isEmpty() ? issuer_ : host;

    for (const core::Role& role : state->roles) {
        if (!role.is_everyone && std::ranges::contains(member->role_ids, role.id)) {
            roles_.push_back(QVariantMap { { QStringLiteral("name"), role_label(role) },
                { QStringLiteral("color"), role.color == 0 ? QColor { } : QColor::fromRgb(static_cast<QRgb>(role.color)) } });
        }
    }

    if (member->joined_at) {
        auto joined = QDateTime::fromMSecsSinceEpoch(member->joined_at->time_since_epoch().count());
        joined_ = QLocale { }.toString(joined.date(), QLocale::ShortFormat);
    }

    connect(&avatars_, &AvatarStore::changed, this, [this](const QString& url) {
        if (url == avatar_url_) {
            emit changed();
        }
    });

    if (bridge_ == nullptr) {
        return;
    }

    connect(bridge_, &Bridge::profile_fetched, this, [this](quint64 request, const PublicProfileInfo& profile) {
        if (request != request_) {
            return;
        }

        avatar_url_ = profile.avatar;
        own_picture_.clear();
        username_ = profile.username;
        display_name_ = profile.display_name;
        bio_ = profile.bio;
        note_.clear();
        emit changed();
    });

    connect(bridge_, &Bridge::profile_failed, this, [this](quint64 request, bool not_found) {
        if (request == request_) {
            note_ = not_found ? tr("This account no longer exists on its ID server.")
                              : tr("Showing what this guild last heard; the ID server could not be reached.");
            emit changed();
        }
    });

    request_ = bridge_->fetch_profile(issuer_, user_id_);
}

QString ProfileView::name() const
{
    return !display_name_.isEmpty() ? display_name_ : !username_.isEmpty() ? username_ : fallback_name_;
}

QString ProfileView::identity() const
{
    QStringList parts;

    if (!username_.isEmpty()) {
        parts << QStringLiteral("@") + username_;
    }

    if (owner_) {
        parts << tr("owner");
    }

    return parts.join(QStringLiteral(" · "));
}

QString ProfileView::avatar() const
{
    QString file = !own_picture_.isEmpty() ? own_picture_ : avatars_.file(issuer_, avatar_url_);
    return avatar_url(file, name(), key_);
}

void ProfileView::copy_user_id()
{
    QGuiApplication::clipboard()->setText(user_id_);
}

void ProfileView::view_profile()
{
    emit profile_requested(key_);
    emit close_requested();
}

void ProfileView::close()
{
    emit close_requested();
}

ProfileWindow::ProfileWindow(Bridge& bridge, const GuildStatePtr& state, const QString& member_id, AvatarStore& avatars, const QString& own_picture)
    : QQuickView { &quick_engine(), nullptr }
    , view_ { new ProfileView { state, member_id, avatars, own_picture, &bridge, this } }
{
    setResizeMode(QQuickView::SizeViewToRootObject);
    setColor(theme_tokens().content);
    setTitle(tr("%1’s Profile").arg(view_->name()));
    setInitialProperties({ { QStringLiteral("profile"), QVariant::fromValue(view_) } });
    loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("Profile"));

    for (const QQmlError& error : errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    connect(this, &QQuickWindow::closing, this, &QObject::deleteLater);
    connect(view_, &ProfileView::close_requested, this, &QWindow::close);
    connect(view_, &ProfileView::changed, this, [this] { setTitle(tr("%1’s Profile").arg(view_->name())); });
}

// The scene lets go of the profile before it goes.
ProfileWindow::~ProfileWindow()
{
    setSource({ });
}

} // namespace binguschat::ui
