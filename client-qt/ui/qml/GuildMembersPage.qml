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

    required property GuildMembers members

    title: qsTrId("guild_members.members")

    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: Theme.space_4

        ColumnLayout {
            Layout.fillHeight: true
            Layout.preferredWidth: Theme.control_large * 7
            Layout.maximumWidth: Theme.control_large * 7
            spacing: Theme.space_2

            TextField {
                Layout.fillWidth: true
                placeholderText: qsTrId("guild_members.search_members")
                text: page.members.filter
                onTextEdited: page.members.filter = text
            }

            PickList {
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: page.members.members

                delegate: T.ItemDelegate {
                    id: row

                    required property var modelData
                    required property int index

                    readonly property bool chosen: index === page.members.current

                    width: ListView.view.width
                    implicitHeight: Theme.control_large
                    leftPadding: Theme.space_2
                    rightPadding: Theme.space_2
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus
                    onClicked: page.members.select(index)

                    contentItem: RowLayout {
                        spacing: Theme.space_2

                        Avatar {
                            size: Theme.control_small
                            source: row.modelData.avatar
                            ring: row.chosen ? Theme.chosen : Theme.surface_side
                        }

                        Label {
                            Layout.fillWidth: true
                            text: row.modelData.name
                            color: row.modelData.color !== "" ? row.modelData.color : row.chosen ? Theme.text : Theme.text_quiet
                        }

                        Label {
                            Layout.maximumWidth: row.width / 3
                            visible: text !== ""
                            text: row.modelData.username
                            size: "small"
                            quiet: true
                        }
                    }

                    background: Rectangle {
                        radius: Theme.radius_small
                        color: row.chosen ? Theme.chosen : "transparent"

                        Tint {
                            radius: parent.radius
                            hovered: row.hovered && !row.chosen
                            pressed: row.down
                        }

                        FocusRing {
                            visible: row.visualFocus
                            control_radius: parent.radius
                        }
                    }
                }
            }

            Hint {
                visible: page.members.partial
                text: qsTrId("guild_members.guild_has_more_members")
            }

            Hint {
                visible: page.members.members.length === 0 && page.members.filter !== ""
                text: qsTrId("guild_members.nobody_matches").arg(page.members.filter)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.members.has_member
            spacing: Theme.space_3

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space_3

                Avatar {
                    size: Theme.control_large + Theme.space_2
                    source: page.members.member_avatar
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0

                    Label {
                        Layout.fillWidth: true
                        text: page.members.member_name
                        size: "heading"
                        strong: true
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: text !== ""
                        text: page.members.member_details
                        quiet: true
                    }
                }
            }

            SectionLabel {
                Layout.topMargin: Theme.space_2
                text: qsTrId("guild_members.roles")
            }

            Flickable {
                id: roles

                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: width
                contentHeight: roles_column.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                clip: true

                T.ScrollBar.vertical: ScrollBar { }

                Column {
                    id: roles_column

                    width: roles.width
                    spacing: Theme.space_2

                    Repeater {
                        model: page.members.member_roles

                        Row {
                            id: role

                            required property var modelData
                            required property int index

                            spacing: Theme.space_2

                            CheckBox {
                                anchors.verticalCenter: parent.verticalCenter
                                text: role.modelData.name
                                checked: role.modelData.given
                                enabled: role.modelData.changeable
                                onToggled: page.members.set_role(role.index, checked)
                            }

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: role.modelData.color !== ""
                                width: Theme.space_2
                                height: width
                                radius: width / 2
                                color: role.modelData.color !== "" ? role.modelData.color : "transparent"
                            }
                        }
                    }

                    Hint {
                        width: roles.width
                        visible: page.members.member_roles.length === 0
                        text: qsTrId("guild_members.guild_has_no_roles")
                    }
                }
            }

            Hint {
                visible: text !== ""
                text: page.members.roles_note
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space_2

                Label {
                    Layout.fillWidth: true
                    text: page.members.status
                    color: page.members.failed ? Theme.alert : Theme.text_quiet
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                }

                Button {
                    text: qsTrId("guild_members.kick")
                    available: page.members.can_kick
                    tip: available ? "" : page.members.kick_tip
                    onActivated: kick_dialog.open()
                }

                Button {
                    text: qsTrId("guild_members.ban")
                    variant: "danger"
                    available: page.members.can_ban
                    tip: available ? "" : page.members.ban_tip
                    onActivated: ban_dialog.open()
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !page.members.has_member
        }
    }

    ConfirmDialog {
        id: kick_dialog

        title: qsTrId("guild_members.kick_member")
        message: qsTrId("guild_members.kick_from_guild_can").arg(page.members.member_name)
        confirm_text: qsTrId("guild_members.kick_confirm")
        onConfirmed: page.members.kick()
    }

    Dialog {
        id: ban_dialog

        function ban() {
            page.members.ban(reason.text)
            close()
        }

        width: Theme.dialog_width
        title: qsTrId("guild_members.ban_member")

        onAboutToShow: reason.clear()
        onOpened: reason.forceActiveFocus(Qt.TabFocusReason)

        contentItem: ColumnLayout {
            spacing: Theme.space_2

            Label {
                Layout.fillWidth: true
                text: qsTrId("guild_members.ban_from_guild_cant").arg(page.members.member_name)
                wrapMode: Text.Wrap
                elide: Text.ElideNone
            }

            SectionLabel {
                Layout.topMargin: Theme.space_2
                text: qsTrId("guild_members.reason_optional")
            }

            TextField {
                id: reason

                Layout.fillWidth: true
                onAccepted: ban_dialog.ban()
            }
        }

        footer: DialogButtons {
            Button {
                text: qsTrId("guild_members.cancel")
                onActivated: ban_dialog.close()
            }

            Button {
                text: qsTrId("guild_members.ban_confirm")
                variant: "danger"
                onActivated: ban_dialog.ban()
            }
        }
    }
}
