// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QString>

#include <functional>

class QWidget;

namespace binguschat::ui {

class AvatarStore;
class GuildActions;
class GuildPage;

[[nodiscard]] GuildPage* overview_page(GuildActions& actions, QWidget* parent);
[[nodiscard]] GuildPage* channels_page(GuildActions& actions, QWidget* parent);
[[nodiscard]] GuildPage* roles_page(GuildActions& actions, QWidget* parent);
// `own_avatar` is the account's picture, which may be newer than the guild's copy.
[[nodiscard]] GuildPage* members_page(GuildActions& actions, AvatarStore& avatars, std::function<QString()> own_avatar, QWidget* parent);
[[nodiscard]] GuildPage* invites_page(GuildActions& actions, QWidget* parent);
[[nodiscard]] GuildPage* bans_page(GuildActions& actions, QWidget* parent);
[[nodiscard]] GuildPage* audit_page(GuildActions& actions, QWidget* parent);

} // namespace binguschat::ui
