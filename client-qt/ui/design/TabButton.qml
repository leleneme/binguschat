// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// One tab of a TabBar: its name, underlined while it is the one shown.
T.TabButton {
    id: tab

    // As wide as its name, not a share of the bar.
    width: implicitWidth
    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    implicitHeight: Theme.control_medium
    leftPadding: Theme.space_3
    rightPadding: Theme.space_3
    hoverEnabled: true
    focusPolicy: Qt.TabFocus

    contentItem: Label {
        text: tab.text
        strong: tab.checked
        quiet: !tab.checked
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    background: Item {
        Tint {
            anchors.fill: parent
            radius: Theme.radius_small
            ink: Theme.text
            hovered: tab.hovered
            pressed: tab.down
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: Theme.focus_width
            color: Theme.accent
            visible: tab.checked
        }

        FocusRing {
            visible: tab.visualFocus
            control_radius: Theme.radius_small
        }
    }
}
