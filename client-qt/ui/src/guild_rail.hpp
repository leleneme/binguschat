// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QAbstractListModel>
#include <QColor>
#include <QPointF>
#include <QObject>
#include <QtQmlIntegration>

namespace binguschat::ui {

class AvatarStore;
class GuildStore;
struct GuildEntry;

// The guild's picture as an image URL, once it is on this device (fetching it if not); empty for
// the initials.
[[nodiscard]] QString guild_picture(AvatarStore& avatars, const GuildEntry& guild);

class GuildRailModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by ClientPage")

    Q_PROPERTY(QString current READ current NOTIFY current_changed)

public:
    // Two letters for a guild's name: the first letters of its first two words.
    [[nodiscard]] static QString initials(const QString& name);

    [[nodiscard]] static QColor color_for(const QString& key);

    enum Role {
        ORIGIN = Qt::UserRole + 1,
        NAME,
        INITIALS,
        PICTURE,
        COLOR,
        UNREAD,
        MENTIONS,
        // Not loaded, or failed: shown faded.
        UNAVAILABLE,
        TIP,
    };

    GuildRailModel(GuildStore& store, AvatarStore& avatars, QObject* parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex& parent = { }) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] const QString& current() const noexcept { return current_; }
    void set_current(const QString& origin);

    Q_INVOKABLE void choose(const QString& origin);
    Q_INVOKABLE void add();

    // `position` is in the view's coordinates.
    Q_INVOKABLE void request_menu(const QString& origin, QPointF position);

signals:
    void current_changed();
    void chosen(const QString& origin);
    void add_requested();
    void menu_requested(const QString& origin, QPointF position);

private:
    void update_guild(const QString& origin);
    [[nodiscard]] int row_of(const QString& origin) const;

    GuildStore& store_;
    AvatarStore& avatars_;
    QStringList origins_;
    QString current_;
};

} // namespace binguschat::ui
