// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// A thin bar that shows while scrolling or under the pointer, and widens to be grabbed.
T.ScrollBar {
    id: bar

    implicitWidth: orientation === Qt.Vertical ? (hovered || pressed ? 10 : 6) + padding * 2 : 100
    implicitHeight: orientation === Qt.Horizontal ? (hovered || pressed ? 10 : 6) + padding * 2 : 100
    padding: 2
    hoverEnabled: true
    minimumSize: 0.1
    visible: policy !== T.ScrollBar.AlwaysOff && size < 1

    Behavior on implicitWidth {
        NumberAnimation { duration: Theme.quick }
    }

    contentItem: Rectangle {
        radius: Math.min(width, height) / 2
        color: Theme.text
        opacity: bar.pressed ? 0.5 : bar.hovered ? 0.4 : bar.active ? 0.25 : 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.quick }
        }
    }
}
