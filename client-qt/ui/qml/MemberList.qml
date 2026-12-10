// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// The guild's members, online then offline when the guild reports presence: each with their avatar
// and presence, their name in their top role's color; offline members faded. A click shows the
// profile card beside the list, a double click the profile window.
Rectangle {
    id: root

    required property SideList list

    color: Theme.surface_side

    SideListBody {
        anchors.fill: parent
        list: root.list

        delegate: Item {
            id: row

            required property int index
            required property string name
            required property string member
            required property string tint
            required property string picture
            required property string status
            required property string tip

            readonly property bool heading: member === ""
            readonly property bool offline: status === "offline"

            width: ListView.view.width - ListView.view.leftMargin - ListView.view.rightMargin
            height: heading ? Theme.row_height : Theme.control_large

            SectionLabel {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.leftMargin: Theme.space_2
                anchors.bottomMargin: Theme.space_1
                text: row.name
                visible: row.heading
            }

            Tint {
                radius: Theme.radius_small
                hovered: pointer_hover.hovered && !row.heading
                pressed: pointer.pressed && !row.heading
            }

            Avatar {
                id: avatar

                anchors.left: parent.left
                anchors.leftMargin: Theme.space_2
                anchors.verticalCenter: parent.verticalCenter
                visible: !row.heading
                source: row.heading ? "" : row.picture
                size: Theme.control_small - Theme.space_1
                presence: row.offline ? "" : row.status
                ring: root.color
                opacity: row.offline ? Theme.unavailable_opacity : 1
            }

            Label {
                anchors.left: avatar.right
                anchors.right: parent.right
                anchors.leftMargin: Theme.space_2
                anchors.rightMargin: Theme.space_2
                anchors.verticalCenter: parent.verticalCenter
                visible: !row.heading
                textFormat: Text.StyledText
                text: Emoji.markup(row.name, Theme.text_body)
                quiet: row.offline
                color: row.offline ? Theme.text_quiet : row.tint !== "" ? row.tint : Theme.text
            }

            // Sees the pointer over text that takes hover events itself.
            HoverHandler {
                id: pointer_hover

                enabled: !row.heading
            }

            MouseArea {
                id: pointer

                anchors.fill: parent
                enabled: !row.heading
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: mouse => {
                    if (mouse.button === Qt.RightButton) {
                        root.list.request_menu(row.index, mapToItem(null, mouse.x, mouse.y))
                    } else {
                        root.list.click(row.index, mapToItem(null, 0, 0))
                    }
                }
                onDoubleClicked: mouse => {
                    if (mouse.button === Qt.LeftButton) {
                        root.list.double_click(row.index)
                    }
                }
            }

            ToolTip {
                text: row.tip
                visible: pointer_hover.hovered && row.tip !== ""
                x: -implicitWidth - Theme.space_2
                y: (parent.height - implicitHeight) / 2
                popupType: T.Popup.Window
            }
        }
    }
}
