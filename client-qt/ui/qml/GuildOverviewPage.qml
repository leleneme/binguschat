// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

SettingsPage {
    id: page

    required property GuildOverview overview

    title: qsTrId("guild_overview.overview")

    AvatarCropper {
        id: cropper

        settings: page.overview
    }

    Connections {
        target: page.overview

        function onCrop_changed() {
            if (page.overview.crop_source !== "" && !cropper.opened) {
                cropper.open()
            }
        }
    }

    SectionLabel {
        visible: page.overview.editable
        text: qsTrId("guild_overview.picture")
    }

    RowLayout {
        visible: page.overview.editable
        spacing: Theme.space_4

        Avatar {
            size: Theme.control_large * 2
            source: page.overview.picture
        }

        ColumnLayout {
            spacing: Theme.space_2

            Button {
                text: qsTrId("guild_overview.change_picture")
                available: !page.overview.busy
                tip: qsTrId("guild_overview.wait_for_last_change")
                onActivated: page.overview.choose_picture()
            }

            Button {
                text: qsTrId("guild_overview.remove_picture")
                available: page.overview.has_picture && !page.overview.busy
                tip: page.overview.busy ? qsTrId("guild_overview.wait_for_last_change") : qsTrId("guild_overview.guild_has_no_picture")
                onActivated: page.overview.remove_picture()
            }
        }
    }

    SectionLabel {
        Layout.topMargin: page.overview.editable ? Theme.space_2 : 0
        text: qsTrId("guild_overview.guild_name")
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
        text: qsTrId("guild_overview.who_can_join")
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
            text: qsTrId("guild_overview.owner")
            quiet: true
        }

        Label {
            Layout.fillWidth: true
            text: page.overview.owner
        }

        Label {
            text: qsTrId("guild_overview.address")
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
        text: qsTrId("guild_overview.only_members_with_manage")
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
