// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// A row in a list: an icon, its text and a count. `selected` is the row being shown; `strong` is
// one with something new; `danger` is one that ends something, like signing out.
T.ItemDelegate {
    id: row

    property string icon_name
    property bool selected: false
    property bool strong: false
    property bool danger: false
    property int count: 0

    implicitWidth: 200
    implicitHeight: Theme.row_height
    leftPadding: Theme.space_2
    rightPadding: Theme.space_2
    spacing: Theme.space_2
    hoverEnabled: true
    focusPolicy: Qt.TabFocus

    contentItem: Item {
        Icon {
            id: icon

            anchors.verticalCenter: parent.verticalCenter
            visible: row.icon_name !== ""
            name: row.icon_name
            size: Theme.icon_small
            color: row.danger ? Theme.danger : row.selected || row.strong ? Theme.text : Theme.text_quiet
        }

        Label {
            anchors.verticalCenter: parent.verticalCenter
            x: icon.visible ? icon.width + row.spacing : 0
            width: parent.width - x - (badge.visible ? badge.width + row.spacing : 0)
            text: row.text
            strong: row.strong
            quiet: !row.selected && !row.strong
            color: row.danger ? Theme.danger : quiet ? Theme.text_quiet : Theme.text
        }

        Badge {
            id: badge

            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            count: row.count
        }
    }

    background: Rectangle {
        radius: Theme.radius_small
        color: row.selected || row.highlighted ? Theme.chosen : "transparent"

        Tint {
            radius: parent.radius
            hovered: row.hovered && !row.selected
            pressed: row.down
        }

        FocusRing {
            visible: row.visualFocus
            control_radius: parent.radius
        }
    }
}
