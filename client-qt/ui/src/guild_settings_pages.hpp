// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "guild_settings_common.hpp"

#include <QImage>
#include <QPointer>
#include <QRectF>
#include <QSize>
#include <QStringList>
#include <QVariantList>
#include <QWindow>

#include <array>
#include <functional>
#include <map>
#include <string>

namespace binguschat::ui {

class AvatarStore;

class GuildOverview : public GuildSection {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by GuildSettings")

    Q_PROPERTY(QString name READ name WRITE set_name NOTIFY draft_changed)
    Q_PROPERTY(int mode READ mode WRITE set_mode NOTIFY draft_changed)
    Q_PROPERTY(bool dirty READ dirty NOTIFY draft_changed)
    Q_PROPERTY(QVariantList modes READ modes CONSTANT FINAL)
    Q_PROPERTY(bool editable READ editable NOTIFY guild_changed)
    Q_PROPERTY(QString owner READ owner NOTIFY guild_changed)
    Q_PROPERTY(QString address READ address NOTIFY guild_changed)

    // The guild's picture as an image URL (its initials without one), and whether there is one.
    Q_PROPERTY(QString picture READ picture NOTIFY guild_changed)
    Q_PROPERTY(bool has_picture READ has_picture NOTIFY guild_changed)

    // The picture being cropped into the guild's, and its size in pixels; empty when none is.
    Q_PROPERTY(QString crop_source READ crop_source NOTIFY crop_changed)
    Q_PROPERTY(QSize crop_size READ crop_size NOTIFY crop_changed)

public:
    GuildOverview(GuildActions& actions, AvatarStore& avatars, QObject* parent);
    ~GuildOverview() override;

    GuildOverview(const GuildOverview&) = delete;
    GuildOverview& operator=(const GuildOverview&) = delete;
    GuildOverview(GuildOverview&&) = delete;
    GuildOverview& operator=(GuildOverview&&) = delete;

    // The window file requests stay above.
    void set_window(QWindow* window) noexcept { window_ = window; }

    void set_state(const GuildStatePtr& state) override;

    [[nodiscard]] const QString& name() const noexcept { return name_; }
    void set_name(const QString& name);
    [[nodiscard]] int mode() const noexcept { return mode_; }
    void set_mode(int mode);
    [[nodiscard]] bool dirty() const;
    [[nodiscard]] QVariantList modes() const;
    [[nodiscard]] bool editable() const;
    [[nodiscard]] QString owner() const;
    [[nodiscard]] QString address() const;
    [[nodiscard]] QString picture() const;
    [[nodiscard]] bool has_picture() const;

    [[nodiscard]] QString crop_source() const { return crop_source_; }
    [[nodiscard]] QSize crop_size() const { return crop_image_.size(); }

    Q_INVOKABLE void choose_picture();

    // In the picture's pixels.
    Q_INVOKABLE void apply_crop(QRectF square);
    Q_INVOKABLE void cancel_crop();
    Q_INVOKABLE void remove_picture();

    Q_INVOKABLE void reset();
    Q_INVOKABLE void apply();

signals:
    void draft_changed();
    void guild_changed();
    void crop_changed();

private:
    void edited();

    AvatarStore& avatars_;
    QPointer<QWindow> window_;
    QImage crop_image_;
    QString crop_source_;

    QString name_;
    int mode_ = -1;
};

class GuildEmojis : public GuildSection {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by GuildSettings")

    // Each emoji: id, name, picture (a file URL, empty until it is downloaded), and who uploaded it:
    // creator_known, creator_name, creator_username (with its @), creator_avatar.
    Q_PROPERTY(QVariantList emojis READ emojis NOTIFY emojis_changed)

    // The name for the next one added, and what is wrong with it; empty when nothing is.
    Q_PROPERTY(QString name READ name WRITE set_name NOTIFY draft_changed)
    Q_PROPERTY(QString name_problem READ name_problem NOTIFY draft_changed)

public:
    GuildEmojis(GuildActions& actions, AvatarStore& avatars, std::function<QString()> own_avatar, QObject* parent);

    // The window file requests stay above.
    void set_window(QWindow* window) noexcept { window_ = window; }

    void set_state(const GuildStatePtr& state) override;

    [[nodiscard]] QVariantList emojis() const;
    [[nodiscard]] const QString& name() const noexcept { return name_; }
    void set_name(const QString& name);
    [[nodiscard]] QString name_problem() const;

    // What is wrong with `name` for an emoji other than `except`, or empty.
    Q_INVOKABLE QString problem_with(const QString& name, const QString& except = QString {}) const;

    // Asks for the image, then adds the emoji with the name typed.
    Q_INVOKABLE void add();
    Q_INVOKABLE void rename(const QString& id, const QString& name);
    Q_INVOKABLE void remove(const QString& id);

signals:
    void emojis_changed();
    void draft_changed();

private:
    [[nodiscard]] QString avatar(const core::Member& member) const;

    AvatarStore& avatars_;
    std::function<QString()> own_avatar_;
    QPointer<QWindow> window_;
    QString name_;
};

class GuildChannels : public GuildSection {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by GuildSettings")

    Q_PROPERTY(QVariantList channels READ channels NOTIFY channels_changed)
    Q_PROPERTY(int current READ current NOTIFY channels_changed)
    Q_PROPERTY(bool has_channel READ has_channel NOTIFY channels_changed)
    Q_PROPERTY(bool voice READ voice NOTIFY channels_changed)
    Q_PROPERTY(bool can_move_up READ can_move_up NOTIFY channels_changed)
    Q_PROPERTY(bool can_move_down READ can_move_down NOTIFY channels_changed)

    Q_PROPERTY(QString name READ name WRITE set_name NOTIFY draft_changed)
    Q_PROPERTY(QString topic READ topic WRITE set_topic NOTIFY draft_changed)
    Q_PROPERTY(int max_topic READ max_topic CONSTANT FINAL)
    Q_PROPERTY(QStringList slowmodes READ slowmodes NOTIFY draft_changed)
    Q_PROPERTY(int slowmode READ slowmode WRITE set_slowmode NOTIFY draft_changed)
    Q_PROPERTY(bool dirty READ dirty NOTIFY draft_changed)

    Q_PROPERTY(QVariantList roles READ roles NOTIFY overrides_changed)
    Q_PROPERTY(int role READ role NOTIFY overrides_changed)
    Q_PROPERTY(QString role_name READ role_name NOTIFY overrides_changed)
    Q_PROPERTY(bool role_editable READ role_editable NOTIFY overrides_changed)
    Q_PROPERTY(QVariantList permissions READ permissions NOTIFY overrides_changed)

public:
    enum Override { DENY, INHERIT, ALLOW };
    Q_ENUM(Override)

    using GuildSection::GuildSection;

    void set_state(const GuildStatePtr& state) override;

    [[nodiscard]] QVariantList channels() const;
    [[nodiscard]] int current() const;
    [[nodiscard]] bool has_channel() const { return channel() != nullptr; }
    [[nodiscard]] bool voice() const;
    [[nodiscard]] bool can_move_up() const;
    [[nodiscard]] bool can_move_down() const;

    [[nodiscard]] const QString& name() const noexcept { return name_; }
    void set_name(const QString& name);
    [[nodiscard]] const QString& topic() const noexcept { return topic_; }
    void set_topic(const QString& topic);
    [[nodiscard]] static int max_topic();
    [[nodiscard]] QStringList slowmodes() const;
    [[nodiscard]] int slowmode() const;
    void set_slowmode(int index);
    [[nodiscard]] bool dirty() const;

    [[nodiscard]] QVariantList roles() const;
    [[nodiscard]] int role() const;
    [[nodiscard]] QString role_name() const;
    [[nodiscard]] bool role_editable() const;
    [[nodiscard]] QVariantList permissions() const;

    Q_INVOKABLE void select(int index);
    Q_INVOKABLE void select_role(int index);
    Q_INVOKABLE void set_override(int permission, int value);
    Q_INVOKABLE void reset();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void create(const QString& name, bool voice);
    Q_INVOKABLE void remove();
    Q_INVOKABLE void move(int step);

signals:
    void channels_changed();
    void draft_changed();
    void overrides_changed();

private:
    [[nodiscard]] const core::Channel* channel() const;
    [[nodiscard]] const core::Role* find_role(const std::string& id) const;
    [[nodiscard]] core::ChannelOverride saved_override(const std::string& role_id) const;
    [[nodiscard]] core::ChannelOverride shown_override(const std::string& role_id) const;
    [[nodiscard]] bool properties_dirty() const;

    void edited();
    void load();
    void choose_role();
    void run_all(std::vector<core::GuildAction> changes);
    void answered();

    std::string channel_id_;
    std::string role_id_;

    // A channel the user just created, to select once it shows up.
    std::string created_;

    QString name_;
    QString topic_;
    std::vector<int> slowmodes_;
    int slowmode_ = 0;
    std::map<std::string, core::ChannelOverride> edits_;
    bool moving_ = false;
    int waiting_ = 0;
    QString failure_;
};

class GuildRoles : public GuildSection {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by GuildSettings")

    Q_PROPERTY(QVariantList roles READ roles NOTIFY roles_changed)
    Q_PROPERTY(int current READ current NOTIFY roles_changed)
    Q_PROPERTY(bool has_role READ has_role NOTIFY roles_changed)
    Q_PROPERTY(QString role_name READ role_name NOTIFY roles_changed)
    Q_PROPERTY(bool manageable READ manageable NOTIFY roles_changed)
    Q_PROPERTY(bool can_rename READ can_rename NOTIFY roles_changed)
    Q_PROPERTY(bool can_delete READ can_delete NOTIFY roles_changed)
    Q_PROPERTY(bool can_move_up READ can_move_up NOTIFY roles_changed)
    Q_PROPERTY(bool can_move_down READ can_move_down NOTIFY roles_changed)

    Q_PROPERTY(QString name READ name WRITE set_name NOTIFY draft_changed)
    Q_PROPERTY(QString color READ color WRITE set_color NOTIFY draft_changed)
    Q_PROPERTY(QStringList colors READ colors CONSTANT FINAL)
    Q_PROPERTY(QVariantList groups READ groups NOTIFY draft_changed)
    Q_PROPERTY(bool dirty READ dirty NOTIFY draft_changed)

public:
    using GuildSection::GuildSection;

    void set_state(const GuildStatePtr& state) override;

    [[nodiscard]] QVariantList roles() const;
    [[nodiscard]] int current() const;
    [[nodiscard]] bool has_role() const { return role() != nullptr; }
    [[nodiscard]] QString role_name() const;
    [[nodiscard]] bool manageable() const;
    [[nodiscard]] bool can_rename() const;
    [[nodiscard]] bool can_delete() const;
    [[nodiscard]] bool can_move_up() const;
    [[nodiscard]] bool can_move_down() const;

    [[nodiscard]] const QString& name() const noexcept { return name_; }
    void set_name(const QString& name);

    // "#rrggbb", or empty for no color.
    [[nodiscard]] QString color() const;
    void set_color(const QString& color);

    [[nodiscard]] static QStringList colors();
    [[nodiscard]] QVariantList groups() const;
    [[nodiscard]] bool dirty() const;

    Q_INVOKABLE void select(int index);
    Q_INVOKABLE void set_permission(int index, bool allowed);
    Q_INVOKABLE void reset();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void create(const QString& name);
    Q_INVOKABLE void remove();
    Q_INVOKABLE void move(int step);

    // Guild-wide permissions first, then the text channels', then the voice channels'.
    static constexpr std::size_t PERMISSIONS = 16;

signals:
    void roles_changed();
    void draft_changed();

private:
    [[nodiscard]] const core::Role* role() const;
    [[nodiscard]] core::GuildPermissions checked() const;

    void edited();
    void load();

    std::string role_id_;
    std::string created_;
    bool moving_ = false;

    QString name_;
    int color_ = 0;
    std::array<bool, PERMISSIONS> checked_ { };
};

class GuildMembers : public GuildSection {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by GuildSettings")

    Q_PROPERTY(QString filter READ filter WRITE set_filter NOTIFY members_changed)
    Q_PROPERTY(QVariantList members READ members NOTIFY members_changed)
    Q_PROPERTY(int current READ current NOTIFY members_changed)
    Q_PROPERTY(bool partial READ partial NOTIFY members_changed)

    Q_PROPERTY(bool has_member READ has_member NOTIFY member_changed)
    Q_PROPERTY(QString member_name READ member_name NOTIFY member_changed)
    Q_PROPERTY(QString member_avatar READ member_avatar NOTIFY member_changed)
    Q_PROPERTY(QString member_details READ member_details NOTIFY member_changed)
    Q_PROPERTY(QVariantList member_roles READ member_roles NOTIFY member_changed)
    Q_PROPERTY(QString roles_note READ roles_note NOTIFY member_changed)
    Q_PROPERTY(bool can_kick READ can_kick NOTIFY member_changed)
    Q_PROPERTY(bool can_ban READ can_ban NOTIFY member_changed)
    Q_PROPERTY(QString kick_tip READ kick_tip NOTIFY member_changed)
    Q_PROPERTY(QString ban_tip READ ban_tip NOTIFY member_changed)

public:
    // `own_avatar` is the account's picture, which may be newer than the guild's copy.
    GuildMembers(GuildActions& actions, AvatarStore& avatars, std::function<QString()> own_avatar, QObject* parent);

    void set_state(const GuildStatePtr& state) override;

    [[nodiscard]] const QString& filter() const noexcept { return filter_; }
    void set_filter(const QString& filter);
    [[nodiscard]] QVariantList members() const;
    [[nodiscard]] int current() const;
    [[nodiscard]] bool partial() const;

    [[nodiscard]] bool has_member() const { return member() != nullptr; }
    [[nodiscard]] QString member_name() const;
    [[nodiscard]] QString member_avatar() const;
    [[nodiscard]] QString member_details() const;
    [[nodiscard]] QVariantList member_roles() const;
    [[nodiscard]] QString roles_note() const;
    [[nodiscard]] bool can_kick() const;
    [[nodiscard]] bool can_ban() const;
    [[nodiscard]] QString kick_tip() const;
    [[nodiscard]] QString ban_tip() const;

    Q_INVOKABLE void select(int index);
    Q_INVOKABLE void set_role(int index, bool given);
    Q_INVOKABLE void kick();
    Q_INVOKABLE void ban(const QString& reason);

signals:
    void members_changed();
    void member_changed();

private:
    [[nodiscard]] const core::Member* member() const;
    [[nodiscard]] QString avatar(const core::Member& member) const;
    [[nodiscard]] bool can_act_on(const core::Member& target) const;
    [[nodiscard]] bool reachable(const core::Member& target) const;
    [[nodiscard]] int top_color(const core::Member& member) const;

    void fill();

    AvatarStore& avatars_;
    std::function<QString()> own_avatar_;
    QString filter_;
    std::vector<const core::Member*> shown_;
    std::string member_id_;
    int pending_ = 0;
};

// A list loaded from the guild each time its page comes into view, one row of it chosen.
class GuildList : public GuildSection {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by GuildSettings")

    Q_PROPERTY(QVariantList rows READ rows NOTIFY rows_changed)
    Q_PROPERTY(int current READ current NOTIFY rows_changed)
    Q_PROPERTY(bool loading READ loading NOTIFY rows_changed)

public:
    using GuildSection::GuildSection;

    void shown() override;

    [[nodiscard]] const QVariantList& rows() const noexcept { return rows_; }
    [[nodiscard]] int current() const noexcept { return current_; }
    [[nodiscard]] bool loading() const noexcept { return loading_; }

    Q_INVOKABLE void select(int index);
    Q_INVOKABLE virtual void refresh() = 0;

signals:
    void rows_changed();

protected:
    void set_rows(QVariantList rows);
    void set_loading(bool loading);

    // The chosen row's "id"; empty when none is chosen.
    [[nodiscard]] QString current_id() const;

    QVariantList rows_;
    int current_ = -1;
    bool loading_ = false;
};

class GuildInvites : public GuildList {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by GuildSettings")

    Q_PROPERTY(QStringList expiries READ expiries CONSTANT FINAL)
    Q_PROPERTY(int default_expiry READ default_expiry CONSTANT FINAL)

public:
    using GuildList::GuildList;

    [[nodiscard]] static QStringList expiries();
    [[nodiscard]] static int default_expiry();

    Q_INVOKABLE void refresh() override;
    Q_INVOKABLE void create(int uses, int expiry);
    Q_INVOKABLE void revoke();

signals:
    // The code is shown only now: the guild keeps a hash of it.
    void created(const QString& address, const QString& code);
};

class GuildBans : public GuildList {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by GuildSettings")

public:
    using GuildList::GuildList;

    Q_INVOKABLE void refresh() override;
    Q_INVOKABLE void unban();
};

// Newest first, a page at a time.
class GuildAudit : public GuildList {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by GuildSettings")

    Q_PROPERTY(bool more READ more NOTIFY rows_changed)

public:
    using GuildList::GuildList;

    [[nodiscard]] bool more() const noexcept { return more_; }

    Q_INVOKABLE void refresh() override;
    Q_INVOKABLE void load_older();

private:
    void fetch(bool fresh);
    [[nodiscard]] QString target_text(const core::AuditEntry& entry) const;

    bool more_ = false;
};

} // namespace binguschat::ui
