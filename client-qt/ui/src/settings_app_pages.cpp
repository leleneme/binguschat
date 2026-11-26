// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "settings_dialog.hpp"
#include "settings_common.hpp"

#include "notifications.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

#include <array>

namespace binguschat::ui {

QWidget* SettingsDialog::build_appearance_page()
{
    auto* content = new QWidget { this };

    themes_ = new QButtonGroup { this };

    auto* layout = new QVBoxLayout { content };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(caption(tr("Theme"), content));

    const std::array<std::pair<QString, ThemeMode>, 3> modes = { {
        { tr("Follow the system"), ThemeMode::SYSTEM },
        { tr("Light"), ThemeMode::LIGHT },
        { tr("Dark"), ThemeMode::DARK },
    } };

    for (const auto& [label, mode] : modes) {
        auto* button = new QRadioButton { label, content };
        themes_->addButton(button, static_cast<int>(mode));
        layout->addWidget(button);
    }

    layout->addSpacing(12);
    layout->addWidget(caption(tr("Layout"), content));

    member_list_ = new QCheckBox { tr("Show the member list beside messages"), content };
    member_list_->setObjectName("member_list");
    layout->addWidget(member_list_);

    return titled_page(tr("Appearance"), content, this);
}

QWidget* SettingsDialog::build_notifications_page()
{
    auto* content = new QWidget { this };
    auto* layout = new QVBoxLayout { content };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    if (notifications_ == nullptr || !notifications_->notifier().available()) {
        layout->addWidget(muted_label(tr("Desktop notifications are not available on this system yet."), content));
    }

    if (notifications_ == nullptr) {
        return titled_page(tr("Notifications"), content, this);
    }

    auto* enabled = new QCheckBox { tr("Show desktop notifications"), content };
    enabled->setObjectName("notifications_enabled");
    enabled->setChecked(notifications_->enabled());

    auto* levels = new QWidget { content };
    auto* levels_layout = new QVBoxLayout { levels };
    levels_layout->setContentsMargins(0, 0, 0, 0);

    auto* group = new QButtonGroup { levels };
    group->setObjectName("notification_levels");

    const std::array<std::pair<QString, NotifyLevel>, 3> choices = { {
        { tr("All messages"), NotifyLevel::ALL },
        { tr("Only mentions of me"), NotifyLevel::MENTIONS },
        { tr("Nothing"), NotifyLevel::NOTHING },
    } };

    for (const auto& [label, level] : choices) {
        auto* button = new QRadioButton { label, levels };
        button->setChecked(notifications_->default_level() == level);
        group->addButton(button, static_cast<int>(level));
        levels_layout->addWidget(button);
    }

    auto* test = new QPushButton { tr("Send a Test Notification"), content };
    test->setObjectName("test_notification");
    test->setEnabled(notifications_->notifier().available());

    layout->addWidget(enabled);
    layout->addSpacing(12);
    layout->addWidget(caption(tr("Notify me about"), content));
    layout->addWidget(levels);
    layout->addWidget(muted_label(tr("For every guild. Right-click a guild or a channel to choose differently there. Messages in the channel "
                                     "you are looking at, and your own, never notify."),
        content));
    layout->addSpacing(12);
    layout->addWidget(test, 0, Qt::AlignLeft);

    levels->setEnabled(enabled->isChecked());

    connect(enabled, &QCheckBox::toggled, this, [this, levels](bool on) {
        notifications_->set_enabled(on);
        levels->setEnabled(on);
    });

    connect(group, &QButtonGroup::idClicked, this, [this](int id) { notifications_->set_default_level(static_cast<NotifyLevel>(id)); });
    connect(test, &QPushButton::clicked, this, [this] { notifications_->show_test(); });

    return titled_page(tr("Notifications"), content, this);
}

} // namespace binguschat::ui
