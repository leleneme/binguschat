// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

SettingsPage {
    id: page

    required property SettingsDialog settings

    title: qsTrId("notification.notifications")

    Hint {
        visible: !page.settings.notifier_available
        text: qsTrId("notification.desktop_notifications_not_available")
    }

    Switch {
        visible: page.settings.has_notifications
        text: qsTrId("notification.show_desktop_notifications")
        checked: page.settings.notifications_enabled
        onToggled: page.settings.notifications_enabled = checked
    }

    SectionLabel {
        Layout.topMargin: Theme.space_3
        visible: page.settings.has_notifications
        text: qsTrId("notification.notify_me_about")
    }

    ColumnLayout {
        visible: page.settings.has_notifications
        spacing: Theme.space_2
        enabled: page.settings.notifications_enabled

        Repeater {
            model: page.settings.notify_choices

            RadioButton {
                required property var modelData

                text: modelData.label
                checked: page.settings.notify_level === modelData.value
                onClicked: page.settings.notify_level = modelData.value
            }
        }
    }

    Hint {
        visible: page.settings.has_notifications
        text: qsTrId("notification.for_every_guild_right")
    }

    Button {
        Layout.topMargin: Theme.space_3
        visible: page.settings.has_notifications
        text: qsTrId("notification.send_test_notification")
        available: page.settings.notifier_available
        tip: qsTrId("notification.desktop_notifications_not_available")
        onActivated: page.settings.show_test_notification()
    }
}
