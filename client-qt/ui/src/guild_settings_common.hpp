// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"

#include <binguschat/core/core.hpp>

#include <QHash>
#include <QObject>
#include <QString>
#include <QtQmlIntegration>

#include <array>
#include <functional>
#include <optional>
#include <utility>

namespace binguschat::ui {

// Runs guild management commands for one guild and calls back with each answer.
class GuildActions : public QObject {
    Q_OBJECT

public:
    using Done = std::function<void(const core::GuildActionResult&)>;
    using Failed = std::function<void(const QString&)>;

    GuildActions(Bridge& bridge, QString origin, QObject* parent);

    [[nodiscard]] const QString& origin() const noexcept;

    // `failed` runs at once when the core refuses the command.
    void run(core::GuildAction action, Done done, Failed failed);

private:
    Bridge& bridge_;
    QString origin_;
    QHash<quint64, std::pair<Done, Failed>> pending_;
};

// One section of the guild settings: it follows the guild, and says what came of the last change it
// made. Each section is the controller of a page in GuildSettingsWindow.qml.
class GuildSection : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by GuildSettings")

    Q_PROPERTY(QString status READ status NOTIFY status_changed)
    Q_PROPERTY(bool failed READ failed NOTIFY status_changed)
    Q_PROPERTY(bool busy READ busy NOTIFY status_changed)

public:
    GuildSection(GuildActions& actions, QObject* parent);

    // The guild changed. Lists follow it; edits the user has not applied stay.
    virtual void set_state(const GuildStatePtr& state);

    // The page came into view; lists loaded on demand load again.
    virtual void shown() { }

    [[nodiscard]] const QString& status() const noexcept { return status_; }
    [[nodiscard]] bool failed() const noexcept { return failed_; }
    [[nodiscard]] bool busy() const noexcept { return busy_; }

signals:
    void status_changed();

protected:
    void set_status(const QString& text, bool failed = false);
    void set_busy(bool busy);

    // Runs the action, saying "Saving…" and then what came of it.
    void save(core::GuildAction action);

    GuildActions& actions_;
    GuildStatePtr state_;

private:
    QString status_;
    bool failed_ = false;
    bool busy_ = false;
};

struct PermissionText {
    bool core::GuildPermissions::* flag;
    const char* name;
    const char* description;
};

// Guild-wide permissions first, then the ones channels can override: the text channels' (the first
// TEXT_CHANNEL_PERMISSIONS), then the voice channels'.
inline constexpr std::size_t TEXT_CHANNEL_PERMISSIONS = 4;

[[nodiscard]] const std::array<PermissionText, 7>& guild_permission_texts();
[[nodiscard]] const std::array<PermissionText, 8>& channel_permission_texts();

// The override field for one of channel_permission_texts(), in the same order.
[[nodiscard]] std::optional<bool> core::ChannelOverride::* override_field(std::size_t index);

// "#rrggbb" for a role's color; empty for none.
[[nodiscard]] QString color_name(int color);

[[nodiscard]] QString role_label(const core::Role& role);

// A member by ID, else the name the server gave, else a short form of the ID.
[[nodiscard]] QString member_label(const core::GuildState* state, const std::optional<std::string>& id,
    const std::optional<std::string>& name = std::nullopt);

// The position of the member's highest role; 0 with only everyone.
[[nodiscard]] int member_rank(const core::GuildState& state, const core::Member& member);

// Whether the signed-in member may manage a role at `position`, or act on a member of that rank.
[[nodiscard]] bool outranks(const core::GuildState& state, int position);

} // namespace binguschat::ui
