// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// A short label for a control, shown after the pointer rests on it.
T.ToolTip {
    id: tip

    delay: 600
    padding: Theme.space_2
    topPadding: Theme.space_1 + 2
    bottomPadding: Theme.space_1 + 2
    y: -implicitHeight - Theme.space_1
    x: (parent ? parent.width - implicitWidth : 0) / 2

    implicitWidth: Math.min(320, contentItem.implicitWidth + leftPadding + rightPadding)
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding

    contentItem: Label {
        text: tip.text
        size: "small"
        wrapMode: Text.Wrap
    }

    background: Rectangle {
        color: Theme.surface_raised
        border.width: Theme.border_width
        border.color: Theme.border
        radius: Theme.radius_small
    }
}
