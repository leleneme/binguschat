// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "guild_settings_pages.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtQmlIntegration>

#include <functional>

class QQuickView;
class QWindow;

namespace binguschat::ui {

class AvatarStore;
class Bridge;
class GuildStore;

// Managing one guild, in a window of its own: its settings, channels, roles, members, invites, bans
// and audit log. Each section needs the permission that goes with it. It is the window's controller:
// GuildSettingsWindow.qml shows its sections and calls what the user does.
class GuildSettings : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by MainWindow")

    Q_PROPERTY(QString name READ name NOTIFY guild_changed)
    Q_PROPERTY(QString origin READ origin CONSTANT FINAL)
    Q_PROPERTY(Page page READ page WRITE set_page NOTIFY page_changed)
    Q_PROPERTY(QVariantList sections READ sections NOTIFY guild_changed)

    Q_PROPERTY(binguschat::ui::GuildOverview* overview READ overview CONSTANT FINAL)
    Q_PROPERTY(binguschat::ui::GuildChannels* channels READ channels CONSTANT FINAL)
    Q_PROPERTY(binguschat::ui::GuildRoles* roles READ roles CONSTANT FINAL)
    Q_PROPERTY(binguschat::ui::GuildMembers* members READ members CONSTANT FINAL)
    Q_PROPERTY(binguschat::ui::GuildInvites* invites READ invites CONSTANT FINAL)
    Q_PROPERTY(binguschat::ui::GuildBans* bans READ bans CONSTANT FINAL)
    Q_PROPERTY(binguschat::ui::GuildAudit* audit READ audit CONSTANT FINAL)

public:
    enum class Page { OVERVIEW, CHANNELS, ROLES, MEMBERS, INVITES, BANS, AUDIT };
    Q_ENUM(Page)

    // `own_avatar` gives the account's picture for the user's own member.
    GuildSettings(Bridge& bridge, GuildStore& store, AvatarStore& avatars, std::function<QString()> own_avatar, const QString& origin,
        QWindow* parent);
    ~GuildSettings() override;

    GuildSettings(const GuildSettings&) = delete;
    GuildSettings& operator=(const GuildSettings&) = delete;
    GuildSettings(GuildSettings&&) = delete;
    GuildSettings& operator=(GuildSettings&&) = delete;

    [[nodiscard]] QString name() const;
    [[nodiscard]] const QString& origin() const noexcept { return origin_; }
    [[nodiscard]] Page page() const noexcept { return page_; }
    void set_page(Page page);

    // { name, allowed, tip } for each page, in order.
    [[nodiscard]] QVariantList sections() const;

    [[nodiscard]] GuildOverview* overview() const noexcept { return overview_; }
    [[nodiscard]] GuildChannels* channels() const noexcept { return channels_; }
    [[nodiscard]] GuildRoles* roles() const noexcept { return roles_; }
    [[nodiscard]] GuildMembers* members() const noexcept { return members_; }
    [[nodiscard]] GuildInvites* invites() const noexcept { return invites_; }
    [[nodiscard]] GuildBans* bans() const noexcept { return bans_; }
    [[nodiscard]] GuildAudit* audit() const noexcept { return audit_; }

    void open();
    void raise();
    Q_INVOKABLE void close();

signals:
    void guild_changed();
    void page_changed();

private:
    [[nodiscard]] bool allowed(Page page) const;
    [[nodiscard]] GuildSection* section(Page page) const;
    void refresh();

    GuildStore& store_;
    QString origin_;
    Page page_ = Page::OVERVIEW;

    GuildActions* actions_ = nullptr;
    GuildOverview* overview_ = nullptr;
    GuildChannels* channels_ = nullptr;
    GuildRoles* roles_ = nullptr;
    GuildMembers* members_ = nullptr;
    GuildInvites* invites_ = nullptr;
    GuildBans* bans_ = nullptr;
    GuildAudit* audit_ = nullptr;

    QQuickView* view_ = nullptr;
};

} // namespace binguschat::ui
