// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"

#include <binguschat/core/core.hpp>

#include <QHash>
#include <QIcon>
#include <QObject>
#include <QString>
#include <QWidget>

#include <array>
#include <functional>
#include <optional>
#include <utility>

class QLabel;
class QPushButton;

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

class EditFooter;

// One section of the guild settings.
class GuildPage : public QWidget {
    Q_OBJECT

public:
    GuildPage(GuildActions& actions, QWidget* parent);

    // The guild changed. Lists follow it; edits the user has not applied stay.
    virtual void set_state(const GuildStatePtr& state) = 0;

    // The page came into view; lists loaded on demand load again.
    virtual void shown() { }

protected:
    // Runs the action, and the footer shows the progress and what came of it.
    void save(EditFooter& footer, core::GuildAction action);

    GuildActions& actions_;
};

// Reset and Apply under an editor, with what the last apply said.
class EditFooter : public QWidget {
    Q_OBJECT

public:
    explicit EditFooter(QWidget* parent);

    void set_dirty(bool dirty);
    void set_busy(bool busy);
    void set_status(const QString& text, bool error = false);

signals:
    void reset();
    void apply();

private:
    void update_buttons();

    QLabel* status_ = nullptr;
    QPushButton* reset_ = nullptr;
    QPushButton* apply_ = nullptr;
    bool dirty_ = false;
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

// A title over content that fills the rest of the page.
[[nodiscard]] QWidget* filled_page(const QString& title, QWidget* content, QWidget* parent);

[[nodiscard]] QIcon color_swatch(int color);

[[nodiscard]] QString role_label(const core::Role& role);

// A member by ID, else the name the server gave, else a short form of the ID.
[[nodiscard]] QString member_label(const core::GuildState* state, const std::optional<std::string>& id,
    const std::optional<std::string>& name = std::nullopt);

// The position of the member's highest role; 0 with only everyone.
[[nodiscard]] int member_rank(const core::GuildState& state, const core::Member& member);

// Whether the signed-in member may manage a role at `position`, or act on a member of that rank.
[[nodiscard]] bool outranks(const core::GuildState& state, int position);

} // namespace binguschat::ui
