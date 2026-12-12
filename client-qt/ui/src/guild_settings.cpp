// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "guild_settings.hpp"

#include "guild_store.hpp"
#include "quick.hpp"
#include "style.hpp"

#include <QCoreApplication>
#include <QQmlError>
#include <QQuickView>
#include <QWindow>

#include <array>

namespace binguschat::ui {

namespace {

    constexpr QSize MINIMUM_SIZE { 860, 560 };
    constexpr QSize INITIAL_SIZE { 1080, 720 };

    struct Section {
        const char* name;

        // The permission the section needs; none for the sections every member can open.
        bool core::GuildPermissions::* needs;
    };

    constexpr std::array<Section, 8> SECTIONS { {
        { QT_TRANSLATE_NOOP("GuildSettings", "Overview"), nullptr },
        { QT_TRANSLATE_NOOP("GuildSettings", "Channels"), &core::GuildPermissions::manage_channels },
        { QT_TRANSLATE_NOOP("GuildSettings", "Emojis"), &core::GuildPermissions::manage_emojis },
        { QT_TRANSLATE_NOOP("GuildSettings", "Roles"), &core::GuildPermissions::manage_roles },
        { QT_TRANSLATE_NOOP("GuildSettings", "Members"), nullptr },
        { QT_TRANSLATE_NOOP("GuildSettings", "Invites"), &core::GuildPermissions::manage_invites },
        { QT_TRANSLATE_NOOP("GuildSettings", "Bans"), &core::GuildPermissions::ban_members },
        { QT_TRANSLATE_NOOP("GuildSettings", "Audit Log"), &core::GuildPermissions::manage_guild },
    } };

    QString needs_text(bool core::GuildPermissions::* flag)
    {
        for (const auto& text : guild_permission_texts()) {
            if (text.flag == flag) {
                return GuildSettings::tr("Needs the %1 permission.").arg(QCoreApplication::translate("GuildSettings", text.name));
            }
        }

        return { };
    }

} // namespace

GuildSettings::GuildSettings(Bridge& bridge, GuildStore& store, AvatarStore& avatars, std::function<QString()> own_avatar, const QString& origin,
    QWindow* parent)
    : QObject { parent }
    , store_ { store }
    , origin_ { origin }
{
    actions_ = new GuildActions { bridge, origin, this };
    overview_ = new GuildOverview { *actions_, avatars, this };
    channels_ = new GuildChannels { *actions_, this };
    emojis_ = new GuildEmojis { *actions_, avatars, own_avatar, this };
    roles_ = new GuildRoles { *actions_, this };
    members_ = new GuildMembers { *actions_, avatars, std::move(own_avatar), this };
    invites_ = new GuildInvites { *actions_, this };
    bans_ = new GuildBans { *actions_, this };
    audit_ = new GuildAudit { *actions_, this };

    connect(&store_, &GuildStore::guild_changed, this, [this](const QString& changed) {
        if (changed == origin_) {
            refresh();
        }
    });

    refresh();

    view_ = new QQuickView { &quick_engine(), nullptr };
    view_->setResizeMode(QQuickView::SizeRootObjectToView);
    view_->setColor(theme_tokens().content);
    view_->setMinimumSize(MINIMUM_SIZE);
    view_->resize(INITIAL_SIZE);

    if (parent != nullptr) {
        view_->setTransientParent(parent);
    }

    overview_->set_window(view_);
    emojis_->set_window(view_);

    view_->setTitle(tr("%1 — Guild Settings").arg(name()));
    connect(this, &GuildSettings::guild_changed, view_, [this] { view_->setTitle(tr("%1 — Guild Settings").arg(name())); });

    view_->setInitialProperties({ { QStringLiteral("guild"), QVariant::fromValue(this) } });
    view_->loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("GuildSettingsWindow"));

    for (const QQmlError& error : view_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    connect(view_, &QWindow::visibleChanged, this, [this](bool visible) {
        if (!visible) {
            deleteLater();
        }
    });
}

GuildSettings::~GuildSettings()
{
    // The view's items let go of the sections before they go.
    delete view_;
}

QString GuildSettings::name() const
{
    const GuildEntry* guild = store_.find(origin_);
    return guild == nullptr ? QString { } : guild->name();
}

void GuildSettings::set_page(Page page)
{
    if (page == page_ || !allowed(page)) {
        return;
    }

    page_ = page;
    emit page_changed();
    section(page_)->shown();
}

QVariantList GuildSettings::sections() const
{
    QVariantList list;

    for (std::size_t index = 0; index < SECTIONS.size(); ++index) {
        bool open = allowed(static_cast<Page>(index));

        list.append(QVariantMap {
            { QStringLiteral("name"), QCoreApplication::translate("GuildSettings", SECTIONS.at(index).name) },
            { QStringLiteral("allowed"), open },
            { QStringLiteral("tip"), open ? QString { } : needs_text(SECTIONS.at(index).needs) },
        });
    }

    return list;
}

void GuildSettings::open()
{
    view_->show();
}

void GuildSettings::raise()
{
    if (view_->windowState() == Qt::WindowMinimized) {
        view_->showNormal();
    }

    view_->raise();
    view_->requestActivate();
}

void GuildSettings::close()
{
    view_->close();
}

bool GuildSettings::allowed(Page page) const
{
    const GuildEntry* guild = store_.find(origin_);
    auto needs = SECTIONS.at(static_cast<std::size_t>(page)).needs;

    if (needs == nullptr) {
        return true;
    }

    return guild != nullptr && guild->state && guild->state->permissions.*needs;
}

GuildSection* GuildSettings::section(Page page) const
{
    switch (page) {
    case Page::OVERVIEW:
        return overview_;
    case Page::CHANNELS:
        return channels_;
    case Page::EMOJIS:
        return emojis_;
    case Page::ROLES:
        return roles_;
    case Page::MEMBERS:
        return members_;
    case Page::INVITES:
        return invites_;
    case Page::BANS:
        return bans_;
    case Page::AUDIT:
        return audit_;
    }

    return overview_;
}

void GuildSettings::refresh()
{
    const GuildEntry* guild = store_.find(origin_);

    if (guild == nullptr) {
        return;
    }

    if (guild->state) {
        for (std::size_t index = 0; index < SECTIONS.size(); ++index) {
            section(static_cast<Page>(index))->set_state(guild->state);
        }
    }

    if (!allowed(page_)) {
        page_ = Page::OVERVIEW;
        emit page_changed();
    }

    emit guild_changed();
}

} // namespace binguschat::ui
