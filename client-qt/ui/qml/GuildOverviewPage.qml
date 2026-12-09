// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// The guild's name and who can join it, with who owns it and where it is.
SettingsPage {
    id: page

    required property GuildOverview overview

    title: qsTr("Overview")

    SectionLabel {
        text: qsTr("Guild Name")
    }

    TextField {
        Layout.fillWidth: true
        maximumLength: 100
        readOnly: !page.overview.editable
        text: page.overview.name
        onTextEdited: page.overview.name = text
        onAccepted: page.overview.apply()
    }

    SectionLabel {
        Layout.topMargin: Theme.space_2
        text: qsTr("Who Can Join")
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.space_3

        Repeater {
            model: page.overview.modes

            ColumnLayout {
                id: mode

                required property var modelData
                required property int index

                Layout.fillWidth: true
                spacing: 0

                RadioButton {
                    id: radio

                    text: mode.modelData.name
                    checkable: false
                    checked: page.overview.mode === mode.index
                    enabled: page.overview.editable
                    onClicked: page.overview.mode = mode.index
                }

                Hint {
                    Layout.leftMargin: radio.indicator.width + radio.spacing
                    text: mode.modelData.description
                }
            }
        }
    }

    GridLayout {
        Layout.topMargin: Theme.space_2
        columns: 2
        columnSpacing: Theme.space_4
        rowSpacing: Theme.space_2

        Label {
            text: qsTr("Owner")
            quiet: true
        }

        Label {
            Layout.fillWidth: true
            text: page.overview.owner
        }

        Label {
            text: qsTr("Address")
            quiet: true
        }

        TextEdit {
            Layout.fillWidth: true
            text: page.overview.address
            readOnly: true
            selectByMouse: true
            color: Theme.text
            selectionColor: Theme.text_selection
            selectedTextColor: Theme.on_text_selection
            font.pixelSize: Theme.text_body
        }
    }

    Hint {
        Layout.topMargin: Theme.space_2
        visible: !page.overview.editable
        text: qsTr("Only members with the Manage Guild permission can change these.")
    }

    EditFooter {
        Layout.fillWidth: true
        Layout.topMargin: Theme.space_2
        visible: page.overview.editable
        section: page.overview
        dirty: page.overview.dirty
        onReset: page.overview.reset()
        onSave: page.overview.apply()
    }
}
