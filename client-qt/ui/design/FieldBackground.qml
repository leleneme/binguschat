// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick

// Under text fields and areas; `invalid` takes the alert's border.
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
}
