// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat/core/guild_state.hpp"

#include <QFont>
#include <QPalette>

#include <vector>

class QLabel;
class QWidget;

namespace binguschat::ui {

// A wrapped label for profile text: its emoji are drawn as Twemoji.
QLabel* profile_label(const QString& text, QWidget* parent, const QFont& font, QPalette::ColorRole role = QPalette::WindowText);

// Roles as chips, wrapping onto further rows.
QWidget* role_chips(const std::vector<const core::Role*>& roles, QWidget* parent);

} // namespace binguschat::ui
