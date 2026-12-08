// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick

// What text fields and areas are drawn on: bordered, the accent's border while typed in, and the
// alert's when what was typed is `invalid`.
Rectangle {
    property bool focused: false
    property bool hovered: false
    property bool invalid: false

    radius: Theme.radius_small
    color: Theme.field
    border.width: focused || invalid ? Theme.focus_width : Theme.border_width
    border.color: invalid ? Theme.alert
        : focused ? Theme.accent
        : hovered ? Qt.alpha(Theme.text, 0.36)
        : Theme.border_strong

    Behavior on border.color {
        ColorAnimation { duration: Theme.quick }
    }
}
