// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import QtQml.Models
import Binguschat
import Binguschat.Design

// The guild's channels: text channels with a "#", strong with a count while unread; then voice
// channels with a speaker (green when the user is in that call), each with the members in it, their
// avatar outlined while they speak and icons for their camera, screen and how they are muted.
// Ctrl+click or a middle click opens a text channel in a new tab; arrows move between them.
Rectangle {
    id: root

    required property SideList list

    color: Theme.surface_side

    SideListBody {
        anchors.fill: parent
        list: root.list

        Keys.onUpPressed: root.list.move(-1)
        Keys.onDownPressed: root.list.move(1)

        delegate: DelegateChooser {
            role: "kind"

            DelegateChoice {
                roleValue: SideList.TEXT

                ChannelRow {
                    icon_name: "hash"
                    selected: root.list.current === channel
                    strong: unread > 0
                }
            }

            DelegateChoice {
                roleValue: SideList.VOICE

                ChannelRow {
                    icon_name: "volume-2"
                    icon_color: (flags & SideList.IN_CALL) ? Theme.speaking : Theme.text_quiet
                }
            }

            DelegateChoice {
                roleValue: SideList.HEADING

                Item {
                    required property string name

                    width: ListView.view.width - ListView.view.leftMargin - ListView.view.rightMargin
                    height: Theme.row_height

                    SectionLabel {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.leftMargin: Theme.space_2
                        anchors.bottomMargin: Theme.space_1
                        text: parent.name
                    }
                }
            }

            DelegateChoice {
                roleValue: SideList.IN_VOICE

                VoiceMemberRow { }
            }
        }
    }

    // A row the pointer can act on, with its tip in a window of its own so the narrow list doesn't
    // cut it.
    component Pointable: Item {
        id: pointable

        required property int index
        required property string tip

        readonly property alias hovered: pointer_hover.hovered
        readonly property alias pressed: pointer.pressed

        width: ListView.view.width - ListView.view.leftMargin - ListView.view.rightMargin

        // Sees the pointer over text that takes hover events itself.
        HoverHandler {
            id: pointer_hover
        }

        MouseArea {
            id: pointer

            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
            onClicked: mouse => {
                const position = mapToItem(null, mouse.x, mouse.y)

                if (mouse.button === Qt.RightButton) {
                    root.list.request_menu(pointable.index, position)
                } else if (mouse.button === Qt.MiddleButton || (mouse.modifiers & Qt.ControlModifier)) {
                    root.list.open_apart(pointable.index)
                } else {
                    root.list.click(pointable.index, mapToItem(null, 0, 0))
                }
            }
        }

        Loader {
            active: pointable.hovered && pointable.tip !== ""

            sourceComponent: ToolTip {
                parent: pointable
                visible: true
                text: pointable.tip
                x: parent.width + Theme.space_2
                y: (parent.height - implicitHeight) / 2
                popupType: T.Popup.Window
            }
        }
    }

    component ChannelRow: Pointable {
        id: row

        required property string name
        required property string channel
        required property int unread
        required property int flags

        property string icon_name
        property color icon_color: selected || strong ? Theme.text : Theme.text_quiet
        property bool selected: false
        property bool strong: false

        height: Theme.row_height

        Rectangle {
            anchors.fill: parent
            radius: Theme.radius_small
            color: row.selected ? Theme.chosen : "transparent"

            Tint {
                radius: parent.radius
                hovered: row.hovered && !row.selected
                pressed: row.pressed
            }
        }

        Icon {
            id: icon

            anchors.left: parent.left
            anchors.leftMargin: Theme.space_2
            anchors.verticalCenter: parent.verticalCenter
            name: row.icon_name
            size: Theme.icon_small
            color: row.icon_color
        }

        Label {
            anchors.left: icon.right
            anchors.right: badge.visible ? badge.left : parent.right
            anchors.leftMargin: Theme.space_2
            anchors.rightMargin: Theme.space_2
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.StyledText
            text: Emoji.markup(row.name, Theme.text_body)
            strong: row.strong
            quiet: !row.selected && !row.strong
        }

        Badge {
            id: badge

            anchors.right: parent.right
            anchors.rightMargin: Theme.space_2
            anchors.verticalCenter: parent.verticalCenter
            count: row.unread
            quiet: true
        }
    }

    component VoiceMemberRow: Pointable {
        id: row

        required property string name
        required property string picture
        required property int flags

        readonly property bool speaking: (flags & SideList.SPEAKING) !== 0

        height: Theme.control_medium - Theme.space_1

        Tint {
            radius: Theme.radius_small
            hovered: row.hovered
            pressed: row.pressed
        }

        Avatar {
            id: avatar

            anchors.left: parent.left
            anchors.leftMargin: Theme.space_2 + Theme.icon_small + Theme.space_2
            anchors.verticalCenter: parent.verticalCenter
            source: row.picture
            size: Theme.icon_medium

            Rectangle {
                anchors.fill: parent
                anchors.margins: -Theme.focus_width
                radius: width / 4
                color: "transparent"
                border.width: Theme.focus_width
                border.color: Theme.speaking
                visible: row.speaking
            }
        }

        Label {
            anchors.left: avatar.right
            anchors.right: icons.left
            anchors.leftMargin: Theme.space_2
            anchors.rightMargin: Theme.space_1
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.StyledText
            text: Emoji.markup(row.name, Theme.text_body)
        }

        Row {
            id: icons

            anchors.right: parent.right
            anchors.rightMargin: Theme.space_2
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space_1

            Icon {
                name: "mic-off"
                size: Theme.icon_small
                color: (row.flags & SideList.SERVER_MUTE) ? Theme.danger : Theme.text_quiet
                visible: (row.flags & (SideList.SELF_MUTE | SideList.SERVER_MUTE)) !== 0
            }

            Icon {
                name: "volume-x"
                size: Theme.icon_small
                color: Theme.text_quiet
                visible: (row.flags & SideList.SELF_DEAF) !== 0
            }

            Icon {
                name: "video"
                size: Theme.icon_small
                color: Theme.text_quiet
                visible: (row.flags & SideList.CAMERA) !== 0
            }

            Icon {
                name: "monitor"
                size: Theme.icon_small
                color: Theme.text_quiet
                visible: (row.flags & SideList.SCREEN) !== 0
            }
        }
    }
}
