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

    title: qsTrId("settings.appearance")

    SectionLabel {
        text: qsTrId("settings.theme")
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
        text: qsTrId("settings.layout")
    }

    Switch {
        text: qsTrId("settings.show_member_list_beside")
        checked: page.settings.member_list
        onToggled: page.settings.choose_member_list(checked)
    }

    SectionLabel {
        Layout.topMargin: Theme.space_3
        text: qsTrId("settings.messages")
    }

    Switch {
        text: qsTrId("settings.load_images_from_links")
        checked: page.settings.linked_images
        onToggled: page.settings.linked_images = checked
    }
}
