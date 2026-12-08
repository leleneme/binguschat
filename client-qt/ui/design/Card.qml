// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// A raised group of related content in a view.
T.Pane {
    implicitWidth: Math.max(implicitBackgroundWidth, contentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight, contentHeight + topPadding + bottomPadding)
    padding: Theme.space_4

    background: Rectangle {
        radius: Theme.radius_large
        color: Theme.surface_raised
        border.width: Theme.border_width
        border.color: Theme.border
    }
}
