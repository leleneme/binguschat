// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

SettingsPage {
    id: page

    required property GuildEmojis emojis

    property string chosen_id
    property string chosen_name

    title: qsTr("Emojis")

    SectionLabel {
        text: qsTr("Add Emoji")
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space_2

        TextField {
            Layout.fillWidth: true
            maximumLength: 32
            placeholderText: qsTr("Emoji name")
            invalid: text !== "" && page.emojis.name_problem !== ""
            text: page.emojis.name
            onTextEdited: page.emojis.name = text
            onAccepted: page.emojis.add()
        }

        Button {
            text: qsTr("Choose Image…")
            variant: "primary"
            available: page.emojis.name_problem === "" && !page.emojis.busy
            tip: page.emojis.busy ? qsTr("Wait for the last change to finish.") : page.emojis.name_problem
            onActivated: page.emojis.add()
        }
    }

    Hint {
        text: qsTr("PNG, JPEG, WebP or GIF, up to 256 KiB. The guild resizes it to 128 pixels, and keeps GIF and WebP animations.")
    }

    Label {
        Layout.fillWidth: true
        visible: page.emojis.status !== ""
        text: page.emojis.status
        color: page.emojis.failed ? Theme.alert : Theme.text_quiet
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    SectionLabel {
        Layout.topMargin: Theme.space_2
        text: qsTr("Emojis")
    }

    Hint {
        visible: page.emojis.emojis.length === 0
        text: qsTr("The guild has no custom emojis yet.")
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.space_2

        Repeater {
            model: page.emojis.emojis

            delegate: RowLayout {
                id: row

                required property var modelData

                readonly property string problem: page.emojis.problem_with(name.text, modelData.id)
                readonly property bool changed: name.text !== modelData.name

                Layout.fillWidth: true
                spacing: Theme.space_3

                Item {
                    Layout.preferredWidth: Theme.control_large
                    Layout.preferredHeight: Theme.control_large

                    Image {
                        anchors.centerIn: parent
                        width: Theme.control_small
                        height: Theme.control_small
                        visible: row.modelData.picture !== ""
                        source: row.modelData.picture
                        sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                    }
                }

                TextField {
                    id: name

                    Layout.fillWidth: true
                    maximumLength: 32
                    invalid: row.changed && row.problem !== ""
                    text: row.modelData.name
                    onAccepted: if (row.changed && row.problem === "") page.emojis.rename(row.modelData.id, text)
                }

                Button {
                    text: qsTr("Rename")
                    available: row.changed && row.problem === "" && !page.emojis.busy
                    tip: page.emojis.busy ? qsTr("Wait for the last change to finish.") : row.changed ? row.problem : qsTr("Type a new name first.")
                    onActivated: page.emojis.rename(row.modelData.id, name.text)
                }

                IconButton {
                    icon_name: "trash-2"
                    tip: qsTr("Delete Emoji")
                    available: !page.emojis.busy
                    onActivated: {
                        page.chosen_id = row.modelData.id
                        page.chosen_name = row.modelData.name
                        delete_dialog.open()
                    }
                }
            }
        }
    }

    ConfirmDialog {
        id: delete_dialog

        title: qsTr("Delete Emoji")
        message: qsTr("Delete :%1:? Messages that use it show its name instead.").arg(page.chosen_name)
        confirm_text: qsTr("Delete")
        onConfirmed: page.emojis.remove(page.chosen_id)
    }
}
