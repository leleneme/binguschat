// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T
import Binguschat.Design

// A role in a list: its color as a dot (a ring when it has none) before its name. `selected` is the
// one being shown, `strong` one with changes of its own, and `muted` one the user can't change.
T.ItemDelegate {
    id: row

    property string swatch
    property bool selected: false
    property bool strong: false
    property bool muted: false

    implicitWidth: 200
    implicitHeight: Theme.row_height
    leftPadding: Theme.space_2
    rightPadding: Theme.space_2
    spacing: Theme.space_2
    hoverEnabled: true
    focusPolicy: Qt.TabFocus

    contentItem: Item {
        Rectangle {
            id: dot

            anchors.verticalCenter: parent.verticalCenter
            width: Theme.space_3
            height: width
            radius: width / 2
            color: row.swatch !== "" ? row.swatch : "transparent"
            border.width: row.swatch !== "" ? 0 : Theme.border_width
            border.color: Theme.border_strong
            opacity: row.muted ? Theme.unavailable_opacity : 1
        }

        Label {
            anchors.verticalCenter: parent.verticalCenter
            x: dot.width + row.spacing
            width: parent.width - x
            text: row.text
            strong: row.strong
            quiet: !row.selected
            opacity: row.muted ? Theme.unavailable_opacity : 1
        }
    }

    background: Rectangle {
        radius: Theme.radius_small
        color: row.selected ? Theme.chosen : "transparent"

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
