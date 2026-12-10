// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// Tabs in a row over what they switch between, on a line across the whole width.
T.TabBar {
    id: bar

    implicitWidth: Math.max(implicitBackgroundWidth, contentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight, contentHeight + topPadding + bottomPadding)
    spacing: Theme.space_1

    contentItem: ListView {
        // Nothing is drawn as a highlight; without this its empty item glides after the current row.
        highlightFollowsCurrentItem: false

        model: bar.contentModel
        currentIndex: bar.currentIndex
        orientation: ListView.Horizontal
        spacing: bar.spacing
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
    }

    background: Item {
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: Theme.border_width
            color: Theme.border
        }
    }
}
