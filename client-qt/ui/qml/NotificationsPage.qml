// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// Whether desktop notifications show, and for what.
SettingsPage {
    id: page

    required property SettingsDialog settings

    title: qsTr("Notifications")

    Hint {
        visible: !page.settings.notifier_available
        text: qsTr("Desktop notifications are not available on this system yet.")
    }

    Switch {
        visible: page.settings.has_notifications
        text: qsTr("Show desktop notifications")
        checked: page.settings.notifications_enabled
        onToggled: page.settings.notifications_enabled = checked
    }

    SectionLabel {
        Layout.topMargin: Theme.space_3
        visible: page.settings.has_notifications
        text: qsTr("Notify me about")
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
        text: qsTr("For every guild. Right-click a guild or a channel to choose differently there. Messages in the channel you are looking at, and your own, never notify.")
    }

    Button {
        Layout.topMargin: Theme.space_3
        visible: page.settings.has_notifications
        text: qsTr("Send a Test Notification")
        available: page.settings.notifier_available
        tip: qsTr("Desktop notifications are not available on this system yet.")
        onActivated: page.settings.show_test_notification()
    }
}
