// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// The theme and the layout, which follow the choices at once.
SettingsPage {
    id: page

    required property SettingsDialog settings

    title: qsTr("Appearance")

    SectionLabel {
        text: qsTr("Theme")
    }

    ColumnLayout {
        spacing: Theme.space_2

        Repeater {
            model: page.settings.theme_choices

            RadioButton {
                required property var modelData

                text: modelData.label
                checked: page.settings.theme === modelData.value
                onClicked: page.settings.choose_theme(modelData.value)
            }
        }
    }

    SectionLabel {
        Layout.topMargin: Theme.space_3
        text: qsTr("Layout")
    }

    Switch {
        text: qsTr("Show the member list beside messages")
        checked: page.settings.member_list
        onToggled: page.settings.choose_member_list(checked)
    }
}
