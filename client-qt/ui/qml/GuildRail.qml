// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// The column of guilds at the window's edge. A pill beside a guild says it is the one shown (tall)
// or has unread messages (short), and grows a little under the pointer; a badge counts mentions.
// Guilds that are not loaded are faded. The "+" at the end joins another guild.
Rectangle {
    id: rail

    required property GuildRailModel guilds

    readonly property int cell: Theme.control_large + Theme.space_2

    color: Theme.surface_rail

    ListView {
        id: list

        anchors.fill: parent
        topMargin: Theme.space_2
        bottomMargin: Theme.space_2
        boundsBehavior: Flickable.StopAtBounds
        model: rail.guilds

        delegate: Item {
            id: guild

            required property string origin
            required property string initials
            required property color color
            required property bool unread
            required property int mentions
            required property bool unavailable
            required property string tip

            readonly property bool chosen: rail.guilds.current === origin

            width: ListView.view.width
            height: rail.cell

            Rectangle {
                x: -width / 2
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.space_2
                height: guild.chosen ? Theme.control_large * 0.6 : pointer_hover.hovered ? Theme.control_large * 0.35 : guild.unread ? Theme.space_2 : 0
                radius: width / 2
                color: Theme.text
                visible: height > 0

                Behavior on height {
                    NumberAnimation { duration: Theme.quick; easing.type: Theme.easing }
                }
            }

            GuildIcon {
                id: icon

                anchors.centerIn: parent
                initials: guild.initials
                fill: guild.color
                opacity: guild.unavailable ? Theme.unavailable_opacity : 1

                Tint {
                    radius: parent.radius
                    ink: Theme.on_accent
                    hovered: pointer_hover.hovered && !guild.chosen
                    pressed: pointer.pressed
                }
            }

            Badge {
                anchors.right: icon.right
                anchors.bottom: icon.bottom
                anchors.rightMargin: -Theme.space_1
                anchors.bottomMargin: -Theme.space_1
                count: guild.mentions
                border.width: Theme.focus_width
                border.color: rail.color
            }

            // Sees the pointer over text that takes hover events itself.
            HoverHandler {
                id: pointer_hover
            }

            MouseArea {
                id: pointer

                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                cursorShape: Qt.PointingHandCursor
                onClicked: mouse => {
                    if (mouse.button === Qt.RightButton) {
                        rail.guilds.request_menu(guild.origin, mapToItem(null, mouse.x, mouse.y))
                    } else {
                        rail.guilds.choose(guild.origin)
                    }
                }
            }

            RailTip {
                text: guild.tip
                visible: pointer_hover.hovered
            }
        }

        footer: Item {
            width: ListView.view.width
            height: rail.cell + (list.count > 0 ? Theme.space_3 : 0)

            Divider {
                anchors.horizontalCenter: parent.horizontalCenter
                y: Theme.space_1
                width: Theme.control_large * 0.6
                visible: list.count > 0
            }

            Rectangle {
                id: add

                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: (rail.cell - height) / 2
                width: Theme.control_large
                height: width
                radius: width / 4
                color: add_pointer_hover.hovered ? Theme.accent : Theme.tile

                Behavior on color {
                    ColorAnimation { duration: Theme.quick }
                }

                Icon {
                    anchors.centerIn: parent
                    name: "plus"
                    size: Theme.icon_medium
                    color: add_pointer_hover.hovered ? Theme.on_accent : Theme.text_quiet
                }

                // Sees the pointer over text that takes hover events itself.
                HoverHandler {
                    id: add_pointer_hover
                }

                MouseArea {
                    id: add_pointer

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: rail.guilds.add()
                }

                RailTip {
                    text: qsTr("Join a Guild")
                    visible: add_pointer_hover.hovered
                }
            }
        }
    }

    // A tip to the right of what it names, in a window of its own so the narrow rail doesn't cut it.
    component RailTip: ToolTip {
        x: parent ? parent.width + Theme.space_2 : 0
        y: parent ? (parent.height - implicitHeight) / 2 : 0
        popupType: T.Popup.Window
    }
}
