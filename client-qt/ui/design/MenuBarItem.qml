// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// A menu's title in the MenuBar.
T.MenuBarItem {
    id: item

    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: Theme.control_small
    leftPadding: Theme.space_2
    rightPadding: Theme.space_2

    contentItem: Label {
        text: item.text.replace(/&(.)/g, "$1")
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        radius: Theme.radius_small
        color: item.highlighted || item.down ? Theme.chosen : item.hovered ? Qt.alpha(Theme.text, Theme.hover_tint) : "transparent"
    }
}
