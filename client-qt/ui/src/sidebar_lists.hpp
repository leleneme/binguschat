// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QPointF>
#include <QStandardItemModel>
#include <QString>
#include <QWidget>
#include <QtQmlIntegration>

#include <functional>

class QQuickWidget;

namespace binguschat::ui {

class AvatarStore;

inline constexpr int CHANNEL_ID = Qt::UserRole + 1;

// Member rows: who they are, for the avatar.
inline constexpr int MEMBER_ID = Qt::UserRole + 2;
inline constexpr int MEMBER_ISSUER = Qt::UserRole + 3;
inline constexpr int MEMBER_AVATAR = Qt::UserRole + 4;

// A text channel's unread messages.
inline constexpr int CHANNEL_UNREAD = Qt::UserRole + 5;

// What a row of the channel list is.
inline constexpr int CHANNEL_KIND = Qt::UserRole + 6;

enum ChannelKind {
    TEXT_CHANNEL,
    SECTION_HEADING,
    VOICE_CHANNEL,

    // A member in the voice channel above; CHANNEL_ID is that channel, and MEMBER_* the member.
    VOICE_MEMBER,
};

// On voice rows: for a member, how they appear; for a channel, whether it is the user's call.
inline constexpr int VOICE_FLAGS = Qt::UserRole + 7;

enum VoiceFlag {
    VOICE_SELF_MUTE = 1,
    VOICE_SELF_DEAF = 2,
    VOICE_SERVER_MUTE = 4,
    VOICE_CAMERA = 8,
    VOICE_SCREEN = 16,
    VOICE_SPEAKING = 32,
    VOICE_IN_CALL = 64,
};

// A core::PresenceStatus, on member rows of guilds that report presence.
inline constexpr int MEMBER_PRESENCE = Qt::UserRole + 8;

// The member's top role color as "#rrggbb", when it has one.
inline constexpr int MEMBER_COLOR = Qt::UserRole + 9;

// Given by SideRows, not stored: the avatar's URL, and the presence as Avatar.qml names it.
inline constexpr int MEMBER_PICTURE = Qt::UserRole + 10;
inline constexpr int MEMBER_STATUS = Qt::UserRole + 11;

// The rows of a side list, for QML: members' avatars come from the avatar store, and are asked for
// only as rows are shown.
class SideRows : public QStandardItemModel {
    Q_OBJECT

public:
    // `own_picture` gives the account's picture for the user's own member (empty for anyone else):
    // it may be newer than the copy the guild has.
    SideRows(AvatarStore& avatars, std::function<QString(const QString&)> own_picture, QObject* parent = nullptr);

    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    void refresh_pictures();

private:
    AvatarStore& avatars_;
    std::function<QString(const QString&)> own_picture_;
};

// What ChannelList.qml and MemberList.qml show and tell. Rows are chosen by their CHANNEL_ID.
class SideList : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by SideListView")

    Q_PROPERTY(QAbstractItemModel* rows READ rows CONSTANT)
    Q_PROPERTY(QString current READ current NOTIFY current_changed)
    Q_PROPERTY(QString heading READ heading NOTIFY heading_changed)
    Q_PROPERTY(QString note READ note NOTIFY note_changed)

public:
    // ChannelKind and VoiceFlag, for QML.
    enum Kind {
        TEXT = TEXT_CHANNEL,
        HEADING = SECTION_HEADING,
        VOICE = VOICE_CHANNEL,
        IN_VOICE = VOICE_MEMBER,
    };
    Q_ENUM(Kind)

    enum Flag {
        SELF_MUTE = VOICE_SELF_MUTE,
        SELF_DEAF = VOICE_SELF_DEAF,
        SERVER_MUTE = VOICE_SERVER_MUTE,
        CAMERA = VOICE_CAMERA,
        SCREEN = VOICE_SCREEN,
        SPEAKING = VOICE_SPEAKING,
        IN_CALL = VOICE_IN_CALL,
    };
    Q_ENUM(Flag)

    explicit SideList(SideRows& rows, QObject* parent = nullptr);

    [[nodiscard]] QAbstractItemModel* rows() const noexcept;

    [[nodiscard]] const QString& current() const noexcept { return current_; }
    void set_current(const QString& key);

    // Above the rows, and below them.
    [[nodiscard]] const QString& heading() const noexcept { return heading_; }
    void set_heading(const QString& heading);
    [[nodiscard]] const QString& note() const noexcept { return note_; }
    void set_note(const QString& note);

    // Positions are in the view's coordinates: for a click, the row's top left.
    Q_INVOKABLE void click(int row, QPointF position);
    Q_INVOKABLE void double_click(int row);
    Q_INVOKABLE void open_apart(int row);
    Q_INVOKABLE void request_menu(int row, QPointF position);

    // Chooses the next selectable row up (negative) or down from the current one.
    Q_INVOKABLE void move(int by);

    // After the rows are cleared and filled again: the list keeps its place, or goes back to the top.
    void refilled(bool keep_place);

signals:
    void current_changed();
    void heading_changed();
    void note_changed();

    void clicked(int row, QPointF position);
    void double_clicked(int row);
    void opened_apart(int row);
    void menu_requested(int row, QPointF position);

    void refill_started();
    void refill_done(bool keep_place);

private:
    SideRows& rows_;
    QString current_;
    QString heading_;
    QString note_;
};

// A list at the side of the window, drawn by a QML component (ChannelList or MemberList).
class SideListView : public QWidget {
    Q_OBJECT

public:
    SideListView(SideRows& rows, const QString& component, QWidget* parent = nullptr);
    ~SideListView() override;

    SideListView(const SideListView&) = delete;
    SideListView& operator=(const SideListView&) = delete;
    SideListView(SideListView&&) = delete;
    SideListView& operator=(SideListView&&) = delete;

    [[nodiscard]] SideRows* model() const noexcept;
    [[nodiscard]] SideList& list() const noexcept;

    [[nodiscard]] const QString& current() const noexcept;

    // As the user would.
    void click(int row);
    void open_apart(int row);

signals:
    void clicked(int row, QPoint position);
    void double_clicked(int row);
    void opened_apart(int row);
    void menu_requested(int row, QPoint position);

protected:
    void changeEvent(QEvent* event) override;

private:
    SideRows& rows_;
    SideList* list_ = nullptr;
    QQuickWidget* quick_ = nullptr;
};

} // namespace binguschat::ui
