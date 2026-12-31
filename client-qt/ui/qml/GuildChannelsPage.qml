// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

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

    title: qsTrId("guild_channels.channels")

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
                tip: qsTrId("guild_channels.new_channel")
                onActivated: create_dialog.open()
            }

            IconButton {
                icon_name: "arrow-up"
                size: "small"
                tip: qsTrId("guild_channels.move_up")
                available: page.channels.can_move_up
                onActivated: page.channels.move(-1)
            }

            IconButton {
                icon_name: "arrow-down"
                size: "small"
                tip: qsTrId("guild_channels.move_down")
                available: page.channels.can_move_down
                onActivated: page.channels.move(1)
            }

            IconButton {
                icon_name: "trash-2"
                size: "small"
                tip: qsTrId("guild_channels.delete_channel")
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
                    text: qsTrId("guild_channels.properties")
                }

                TabButton {
                    text: qsTrId("guild_channels.permissions")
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
                            text: qsTrId("guild_channels.channel_name")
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
                                text: qsTrId("guild_channels.topic")
                            }

                            Label {
                                text: qsTrId("guild_channels.length").arg(page.channels.topic.length).arg(page.channels.max_topic)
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
                            text: qsTrId("guild_channels.slowmode")
                        }

                        ComboBox {
                            model: page.channels.slowmodes
                            currentIndex: page.channels.slowmode
                            onActivated: index => page.channels.slowmode = index
                        }

                        Hint {
                            text: qsTrId("guild_channels.how_long_members_wait")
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
                            text: qsTrId("guild_channels.roles_in_bold_have")
                        }

                        Label {
                            Layout.fillWidth: true
                            Layout.topMargin: Theme.space_2
                            text: qsTrId("guild_channels.in_channel").arg(page.channels.role_name)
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
                                    model: [qsTrId("guild_channels.deny"), qsTrId("guild_channels.default"), qsTrId("guild_channels.allow")]
                                    current_index: permission.modelData.value
                                    enabled: page.channels.role_editable
                                    onChosen: index => page.channels.set_override(permission.modelData.index, index)
                                }
                            }
                        }

                        Hint {
                            Layout.topMargin: Theme.space_2
                            text: page.channels.role_editable
                                ? qsTrId("guild_channels.default_follows_role_own")
                                : qsTrId("guild_channels.role_ranked_at_above")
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
                text: qsTrId("guild_channels.guild_has_no_channels")
                quiet: true
            }

            Button {
                Layout.alignment: Qt.AlignHCenter
                text: qsTrId("guild_channels.new_channel_title")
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

        title: qsTrId("guild_channels.unsaved_changes")
        message: qsTrId("guild_channels.discard_changes").arg(page.channel_name)
        confirm_text: qsTrId("guild_channels.discard")
        onConfirmed: page.channels.select(page.pending_channel)
    }

    ConfirmDialog {
        id: delete_dialog

        title: qsTrId("guild_channels.delete_channel")
        message: qsTrId("guild_channels.delete_nobody_see_anymore").arg(page.channel_name)
        confirm_text: qsTrId("guild_channels.delete_channel")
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
        title: qsTrId("guild_channels.new_channel")

        onAboutToShow: {
            new_name.clear()
            kind.current_index = 0
        }

        onOpened: new_name.forceActiveFocus(Qt.TabFocusReason)

        contentItem: ColumnLayout {
            spacing: Theme.space_2

            SectionLabel {
                text: qsTrId("guild_channels.type")
            }

            SegmentedControl {
                id: kind

                Layout.fillWidth: true
                model: [qsTrId("guild_channels.type_text"), qsTrId("guild_channels.type_voice")]
            }

            SectionLabel {
                Layout.topMargin: Theme.space_2
                text: qsTrId("guild_channels.channel_name")
            }

            TextField {
                id: new_name

                Layout.fillWidth: true
                maximumLength: 100
                placeholderText: kind.current_index === 1 ? qsTrId("guild_channels.lounge") : qsTrId("guild_channels.general")
                onAccepted: create_dialog.create()
            }
        }

        footer: DialogButtons {
            Button {
                text: qsTrId("guild_channels.cancel")
                onActivated: create_dialog.close()
            }

            Button {
                text: qsTrId("guild_channels.create_channel")
                variant: "primary"
                available: create_dialog.ready
                tip: available ? "" : qsTrId("guild_channels.give_channel_name")
                onActivated: create_dialog.create()
            }
        }
    }
}
