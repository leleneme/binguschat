// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

SettingsPage {
    id: page

    required property GuildEmojis emojis

    property string chosen_id
    property string chosen_name

    function ask_delete(emoji) {
        chosen_id = emoji.id
        chosen_name = emoji.name
        delete_dialog.open()
    }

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

    Rectangle {
        id: table

        readonly property real image_width: Theme.control_large + Theme.space_2
        readonly property real actions_width: Theme.control_large * 3
        readonly property real cell_width: width - Theme.space_3 * 2 - image_width - actions_width

        Layout.fillWidth: true
        visible: page.emojis.emojis.length > 0
        implicitHeight: titles.height + Theme.border_width + rows.implicitHeight + Theme.border_width * 2
        radius: Theme.radius_small
        color: Theme.surface
        border.width: Theme.border_width
        border.color: Theme.border

        Row {
            id: titles

            x: Theme.space_3
            height: Theme.row_height

            Label {
                width: table.image_width
                height: titles.height
                verticalAlignment: Text.AlignVCenter
                text: qsTr("Image")
                size: "small"
                strong: true
                quiet: true
            }

            Label {
                width: table.cell_width * 2 / 5
                height: titles.height
                verticalAlignment: Text.AlignVCenter
                text: qsTr("Name")
                size: "small"
                strong: true
                quiet: true
            }

            Label {
                width: table.cell_width * 3 / 5
                height: titles.height
                verticalAlignment: Text.AlignVCenter
                text: qsTr("Uploaded by")
                size: "small"
                strong: true
                quiet: true
            }
        }

        Divider {
            y: titles.height
            width: parent.width
        }

        Column {
            id: rows

            y: titles.height + Theme.border_width
            width: parent.width

            Repeater {
                model: page.emojis.emojis

                delegate: T.ItemDelegate {
                    id: row

                    required property var modelData

                    readonly property string problem: page.emojis.problem_with(name_field.text, modelData.id)
                    readonly property bool changed: name_field.text !== modelData.name
                    readonly property bool tools_shown: hovered || visualFocus || rename.activeFocus || delete_button.activeFocus || editing

                    property bool editing: false

                    function begin_rename() {
                        editing = true
                        name_field.text = modelData.name
                        name_field.forceActiveFocus()
                        name_field.selectAll()
                    }

                    function finish_rename() {
                        if (changed && problem === "") {
                            page.emojis.rename(modelData.id, name_field.text)
                        }

                        editing = false
                    }

                    width: rows.width
                    height: Theme.control_large + Theme.space_1
                    leftPadding: Theme.space_3
                    rightPadding: Theme.space_3
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus

                    Accessible.name: modelData.name

                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_F2) {
                            begin_rename()
                            event.accepted = true
                        } else if (event.key === Qt.Key_Delete) {
                            page.ask_delete(modelData)
                            event.accepted = true
                        }
                    }

                    contentItem: Row {
                        Item {
                            width: table.image_width
                            height: row.height

                            Image {
                                anchors.verticalCenter: parent.verticalCenter
                                width: Theme.control_small
                                height: Theme.control_small
                                visible: row.modelData.picture !== "" && !row.modelData.animated
                                source: row.modelData.animated ? "" : row.modelData.picture
                                sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                            }

                            AnimatedEmoji {
                                anchors.verticalCenter: parent.verticalCenter
                                width: Theme.control_small
                                height: Theme.control_small
                                visible: row.modelData.picture !== "" && row.modelData.animated
                                source: row.modelData.animated ? row.modelData.picture : ""
                            }
                        }

                        Item {
                            width: table.cell_width * 2 / 5
                            height: row.height

                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - Theme.space_2
                                visible: !row.editing
                                text: row.modelData.name
                            }

                            TextField {
                                id: name_field

                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - Theme.space_2
                                height: Theme.control_small
                                visible: row.editing
                                maximumLength: 32
                                invalid: row.changed && row.problem !== ""
                                onAccepted: row.finish_rename()
                                Keys.onEscapePressed: row.editing = false

                                onActiveFocusChanged: {
                                    if (!activeFocus) {
                                        Qt.callLater(() => {
                                            if (row.editing && !name_field.activeFocus && !rename.activeFocus) {
                                                row.editing = false
                                            }
                                        })
                                    }
                                }
                            }
                        }

                        RowLayout {
                            width: table.cell_width * 3 / 5
                            height: row.height
                            spacing: Theme.space_2

                            Avatar {
                                size: Theme.control_small
                                visible: row.modelData.creator_known
                                source: row.modelData.creator_avatar
                                ring: Theme.surface
                            }

                            Rectangle {
                                Layout.preferredWidth: Theme.control_small
                                Layout.preferredHeight: Theme.control_small
                                visible: !row.modelData.creator_known
                                radius: Theme.radius_small
                                color: Theme.surface_side

                                Icon {
                                    anchors.centerIn: parent
                                    name: "user"
                                    size: Theme.icon_small
                                    color: Theme.text_quiet
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0

                                Label {
                                    Layout.fillWidth: true
                                    text: row.modelData.creator_known ? row.modelData.creator_name : qsTr("Unknown member")
                                    quiet: !row.modelData.creator_known
                                }

                                Label {
                                    Layout.fillWidth: true
                                    visible: text !== ""
                                    text: row.modelData.creator_username
                                    size: "small"
                                    quiet: true
                                }
                            }
                        }

                        Item {
                            width: table.actions_width
                            height: row.height
                        }
                    }

                    Row {
                        anchors.right: parent.right
                        anchors.rightMargin: Theme.space_3
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: Theme.space_1
                        opacity: row.tools_shown ? 1 : 0

                        Button {
                            id: rename

                            text: row.editing ? qsTr("Save") : qsTr("Rename")
                            variant: "quiet"
                            size: "small"
                            available: !page.emojis.busy && (!row.editing || (row.changed && row.problem === ""))
                            tip: page.emojis.busy ? qsTr("Wait for the last change to finish.") : row.editing ? row.problem : ""
                            onActivated: if (row.editing) row.finish_rename(); else row.begin_rename()
                        }

                        IconButton {
                            id: delete_button

                            icon_name: "trash-2"
                            size: "small"
                            tip: qsTr("Delete Emoji")
                            available: !page.emojis.busy
                            onActivated: page.ask_delete(row.modelData)
                        }
                    }

                    background: Rectangle {
                        radius: Theme.radius_small
                        color: Theme.surface

                        Tint {
                            radius: parent.radius
                            hovered: row.hovered
                            pressed: false
                        }

                        FocusRing {
                            visible: row.visualFocus
                            control_radius: parent.radius
                        }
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
