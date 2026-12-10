// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T

// Panes side by side (or one over another), with a line between them to drag.
T.SplitView {
    id: split

    implicitWidth: contentWidth
    implicitHeight: contentHeight

    handle: Rectangle {
        implicitWidth: split.orientation === Qt.Horizontal ? Theme.border_width : split.width
        implicitHeight: split.orientation === Qt.Horizontal ? split.height : Theme.border_width
        color: T.SplitHandle.pressed || T.SplitHandle.hovered ? Theme.border_strong : Theme.border

        // Easier to catch than the line itself.
        containmentMask: Item {
            x: split.orientation === Qt.Horizontal ? -Theme.space_1 : 0
            y: split.orientation === Qt.Horizontal ? 0 : -Theme.space_1
            width: split.orientation === Qt.Horizontal ? Theme.space_2 : split.width
            height: split.orientation === Qt.Horizontal ? split.height : Theme.space_2
        }
    }
}
