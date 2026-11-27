// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

class QWidget;

namespace binguschat::ui {

class AvatarStore;
class GuildActions;
class GuildPage;

[[nodiscard]] GuildPage* overview_page(GuildActions& actions, QWidget* parent);
[[nodiscard]] GuildPage* channels_page(GuildActions& actions, QWidget* parent);
[[nodiscard]] GuildPage* roles_page(GuildActions& actions, QWidget* parent);
[[nodiscard]] GuildPage* members_page(GuildActions& actions, AvatarStore& avatars, QWidget* parent);
[[nodiscard]] GuildPage* invites_page(GuildActions& actions, QWidget* parent);
[[nodiscard]] GuildPage* bans_page(GuildActions& actions, QWidget* parent);
[[nodiscard]] GuildPage* audit_page(GuildActions& actions, QWidget* parent);

} // namespace binguschat::ui
