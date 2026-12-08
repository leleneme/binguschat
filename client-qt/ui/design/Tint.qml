// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick

// The wash over a control while hovered or pressed, in the control's own ink. Give it the control's
// radius.
Rectangle {
    property color ink: Theme.text
    property bool hovered: false
    property bool pressed: false

    anchors.fill: parent
    color: ink
    opacity: pressed ? Theme.press_tint : hovered ? Theme.hover_tint : 0

    Behavior on opacity {
        NumberAnimation { duration: Theme.quick }
    }
}
