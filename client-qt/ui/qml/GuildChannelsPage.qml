// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// The channels in order on the left; the chosen one's name, topic and slowmode, and what each role
// may do in it, on the right.
GuildPage {
    id: page

    required property GuildChannels channels

    // The channel or role to show once the user agrees to drop their changes.
    property int pending_channel: -1

    readonly property string channel_name: channels.current >= 0 && channels.current < channels.channels.length
        ? channels.channels[channels.current].name : ""

    function choose(index) {
        if (index === channels.current) {
            return
        }

        if (channels.dirty) {
            pending_channel = index
            discard_dialog.open()
        } else {
            channels.select(index)
        }
    }

    title: qsTr("Channels")

    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: Theme.space_4

        PickList {
            Layout.fillHeight: true
            Layout.preferredWidth: Theme.control_large * 5
            model: page.channels.channels

            IconButton {
                icon_name: "plus"
                size: "small"
                tip: qsTr("New Channel")
                onActivated: create_dialog.open()
            }

            IconButton {
                icon_name: "arrow-up"
                size: "small"
                tip: qsTr("Move Up")
                available: page.channels.can_move_up
                onActivated: page.channels.move(-1)
            }

            IconButton {
                icon_name: "arrow-down"
                size: "small"
                tip: qsTr("Move Down")
                available: page.channels.can_move_down
                onActivated: page.channels.move(1)
            }

            IconButton {
                icon_name: "trash-2"
                size: "small"
                tip: qsTr("Delete Channel")
                available: page.channels.has_channel
                onActivated: delete_dialog.open()
            }

            delegate: ListRow {
                required property var modelData
                required property int index

                width: ListView.view.width
                icon_name: modelData.voice ? "volume-2" : "hash"
                text: modelData.name
                selected: index === page.channels.current
                onClicked: page.choose(index)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.channels.has_channel
            spacing: Theme.space_3

            TabBar {
                id: tabs

                Layout.fillWidth: true

                TabButton {
                    text: qsTr("Properties")
                }

                TabButton {
                    text: qsTr("Permissions")
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: tabs.currentIndex

                Flickable {
                    id: properties

                    contentWidth: width
                    contentHeight: properties_column.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true

                    T.ScrollBar.vertical: ScrollBar { }

                    ColumnLayout {
                        id: properties_column

                        width: properties.width
                        spacing: Theme.space_2

                        SectionLabel {
                            text: qsTr("Channel Name")
                        }

                        TextField {
                            Layout.fillWidth: true
                            maximumLength: 100
                            text: page.channels.name
                            onTextEdited: page.channels.name = text
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: Theme.space_3

                            SectionLabel {
                                Layout.fillWidth: true
                                text: qsTr("Topic")
                            }

                            Label {
                                text: qsTr("%1 / %2").arg(page.channels.topic.length).arg(page.channels.max_topic)
                                size: "small"
                                quiet: true
                                color: page.channels.topic.length > page.channels.max_topic ? Theme.alert : Theme.text_quiet
                            }
                        }

                        TextArea {
                            Layout.fillWidth: true
                            Layout.minimumHeight: Theme.control_large * 3
                            text: page.channels.topic
                            invalid: page.channels.topic.length > page.channels.max_topic
                            onTextChanged: page.channels.topic = text
                        }

                        SectionLabel {
                            Layout.topMargin: Theme.space_3
                            text: qsTr("Slowmode")
                        }

                        ComboBox {
                            model: page.channels.slowmodes
                            currentIndex: page.channels.slowmode
                            onActivated: index => page.channels.slowmode = index
                        }

                        Hint {
                            text: qsTr("How long members wait between messages. Members who can manage messages are not slowed.")
                        }
                    }
                }

                Flickable {
                    id: overrides

                    contentWidth: width
                    contentHeight: overrides_column.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true

                    T.ScrollBar.vertical: ScrollBar { }

                    ColumnLayout {
                        id: overrides_column

                        width: overrides.width
                        spacing: Theme.space_3

                        Flow {
                            Layout.fillWidth: true
                            spacing: Theme.space_2

                            Repeater {
                                model: page.channels.roles

                                RoleChip {
                                    required property var modelData
                                    required property int index

                                    text: modelData.name
                                    swatch: modelData.color
                                    overridden: modelData.overridden
                                    chosen: index === page.channels.role
                                    onClicked: page.channels.select_role(index)
                                }
                            }
                        }

                        Hint {
                            text: qsTr("Roles in bold have settings of their own in this channel.")
                        }

                        Label {
                            Layout.fillWidth: true
                            Layout.topMargin: Theme.space_2
                            text: qsTr("%1 in this channel").arg(page.channels.role_name)
                            strong: true
                        }

                        Repeater {
                            model: page.channels.permissions

                            RowLayout {
                                id: permission

                                required property var modelData

                                Layout.fillWidth: true
                                spacing: Theme.space_3

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 0

                                    Label {
                                        Layout.fillWidth: true
                                        text: permission.modelData.name
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: permission.modelData.inherited
                                        size: "small"
                                        quiet: true
                                        wrapMode: Text.Wrap
                                        elide: Text.ElideNone
                                    }
                                }

                                SegmentedControl {
                                    model: [qsTr("Deny"), qsTr("Default"), qsTr("Allow")]
                                    current_index: permission.modelData.value
                                    enabled: page.channels.role_editable
                                    onChosen: index => page.channels.set_override(permission.modelData.index, index)
                                }
                            }
                        }

                        Hint {
                            Layout.topMargin: Theme.space_2
                            text: page.channels.role_editable
                                ? qsTr("Default follows the role's own setting. A member gets a permission when any of their roles allows it.")
                                : qsTr("This role is ranked at or above your highest role, so you can't change it.")
                        }
                    }
                }
            }

            EditFooter {
                Layout.fillWidth: true
                section: page.channels
                dirty: page.channels.dirty
                onReset: page.channels.reset()
                onSave: page.channels.apply()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !page.channels.has_channel
            spacing: Theme.space_3

            Item {
                Layout.fillHeight: true
            }

            Label {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("This guild has no channels yet.")
                quiet: true
            }

            Button {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("New Channel…")
                variant: "primary"
                onActivated: create_dialog.open()
            }

            Item {
                Layout.fillHeight: true
            }
        }
    }

    // A role to show the permissions of: its color, and its name in bold when it has settings of
    // its own in this channel.
    component RoleChip: T.AbstractButton {
        id: chip

        property string swatch
        property bool overridden
        property bool chosen

        implicitWidth: implicitContentWidth + leftPadding + rightPadding
        implicitHeight: Theme.control_small
        leftPadding: Theme.space_3
        rightPadding: Theme.space_3
        spacing: Theme.space_2
        hoverEnabled: true
        focusPolicy: Qt.TabFocus

        contentItem: Row {
            spacing: chip.spacing

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.space_2
                height: width
                radius: width / 2
                color: chip.swatch !== "" ? chip.swatch : "transparent"
                border.width: chip.swatch !== "" ? 0 : Theme.border_width
                border.color: Theme.border_strong
            }

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: chip.text
                strong: chip.overridden
                quiet: !chip.chosen && !chip.overridden
            }
        }

        background: Rectangle {
            radius: height / 2
            color: chip.chosen ? Theme.chosen : "transparent"
            border.width: chip.chosen ? 0 : Theme.border_width
            border.color: Theme.border

            Tint {
                radius: parent.radius
                hovered: chip.hovered && !chip.chosen
                pressed: chip.down
            }

            FocusRing {
                visible: chip.visualFocus
                control_radius: parent.radius
            }
        }
    }

    ConfirmDialog {
        id: discard_dialog

        title: qsTr("Unsaved Changes")
        message: qsTr("Discard the changes to #%1?").arg(page.channel_name)
        confirm_text: qsTr("Discard")
        onConfirmed: page.channels.select(page.pending_channel)
    }

    ConfirmDialog {
        id: delete_dialog

        title: qsTr("Delete Channel")
        message: qsTr("Delete #%1? Nobody will see it anymore. Its messages stay stored until the guild's operator purges them.").arg(page.channel_name)
        confirm_text: qsTr("Delete Channel")
        onConfirmed: page.channels.remove()
    }

    Dialog {
        id: create_dialog

        readonly property bool ready: new_name.text.trim() !== ""

        function create() {
            if (ready) {
                page.channels.create(new_name.text, kind.current_index === 1)
                close()
            }
        }

        width: Theme.dialog_width
        title: qsTr("New Channel")

        onAboutToShow: {
            new_name.clear()
            kind.current_index = 0
        }

        onOpened: new_name.forceActiveFocus(Qt.TabFocusReason)

        contentItem: ColumnLayout {
            spacing: Theme.space_2

            SectionLabel {
                text: qsTr("Type")
            }

            SegmentedControl {
                id: kind

                Layout.fillWidth: true
                model: [qsTr("Text"), qsTr("Voice")]
            }

            SectionLabel {
                Layout.topMargin: Theme.space_2
                text: qsTr("Channel Name")
            }

            TextField {
                id: new_name

                Layout.fillWidth: true
                maximumLength: 100
                placeholderText: kind.current_index === 1 ? qsTr("Lounge") : qsTr("general")
                onAccepted: create_dialog.create()
            }
        }

        footer: DialogButtons {
            Button {
                text: qsTr("Cancel")
                onActivated: create_dialog.close()
            }

            Button {
                text: qsTr("Create Channel")
                variant: "primary"
                available: create_dialog.ready
                tip: available ? "" : qsTr("Give the channel a name.")
                onActivated: create_dialog.create()
            }
        }
    }
}
