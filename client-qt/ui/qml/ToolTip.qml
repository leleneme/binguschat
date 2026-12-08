// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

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
        font.pixelSize: Theme.text_small
        wrapMode: Text.Wrap
    }

    background: Rectangle {
        color: Theme.raised
        border.color: Theme.line
        radius: Theme.radius_small
    }
}
