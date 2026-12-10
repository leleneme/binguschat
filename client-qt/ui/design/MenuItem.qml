// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T

// An action in a Menu, with an icon or a check mark before it if given, and its keys or a submenu's arrow after it.
// A `destructive` one is in the danger color. A hidden one takes no room.
T.MenuItem {
    id: entry

    property string icon_name
    property bool destructive: false

    // The keys that run it, as the user reads them.
    property string keys

    // A colored dot before the text, as for a presence; none while transparent.
    property color dot: "transparent"

    // Shown while the pointer rests on it.
    property string tip

    readonly property color ink: destructive ? Theme.danger : Theme.text

    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    implicitHeight: visible ? Theme.row_height : 0
    height: implicitHeight
    leftPadding: Theme.space_2
    rightPadding: Theme.space_3
    spacing: Theme.space_2
    opacity: enabled ? 1 : Theme.unavailable_opacity

    contentItem: Item {
        implicitWidth: lead.implicitWidth + (trail.implicitWidth > 0 ? Theme.space_6 + trail.implicitWidth : 0)
        implicitHeight: lead.implicitHeight

        Row {
            id: lead

            anchors.verticalCenter: parent.verticalCenter
            spacing: entry.spacing

            // Kept for every item, so the labels line up.
            Item {
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.icon_small
                height: Theme.icon_small

                Icon {
                    visible: entry.checkable ? entry.checked : entry.icon_name !== ""
                    name: entry.checkable ? "check" : entry.icon_name
                    size: Theme.icon_small
                    color: entry.ink
                }
            }

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                visible: entry.dot.a > 0
                width: Theme.space_3
                height: width
                radius: width / 2
                color: entry.dot
            }

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: entry.text.replace(/&(.)/g, "$1")
                color: entry.ink
            }
        }

        Item {
            id: trail

            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            implicitWidth: entry.subMenu ? arrow.width : keys.visible ? keys.implicitWidth : 0
            implicitHeight: keys.implicitHeight
            width: implicitWidth

            Label {
                id: keys

                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: !entry.subMenu && entry.keys !== ""
                text: entry.keys
                quiet: true
            }

            Icon {
                id: arrow

                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: entry.subMenu !== null
                name: "chevron-right"
                size: Theme.icon_small
                color: entry.ink
            }
        }
    }

    background: Rectangle {
        radius: Theme.radius_small
        color: entry.highlighted ? Theme.chosen : "transparent"
    }

    Loader {
        active: entry.hovered && entry.tip !== ""

        sourceComponent: ToolTip {
            parent: entry
            visible: true
            text: entry.tip
        }
    }
}
