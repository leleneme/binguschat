// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick

// The ground of what floats over a view: menus, lists that drop down, dialogs. Raised, bordered and
// shadowed.
Item {
    property real radius: Theme.radius_large

    Elevation {
        anchors.fill: parent
        radius: parent.radius
    }

    Rectangle {
        anchors.fill: parent
        radius: parent.radius
        color: Theme.surface_raised
        border.width: Theme.border_width
        border.color: Theme.border
    }
}
