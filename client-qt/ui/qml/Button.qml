// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// The view's main action: the accent color, with its label.
T.Button {
    id: button

    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    implicitHeight: Theme.control_height
    leftPadding: Theme.space_5
    rightPadding: Theme.space_5
    hoverEnabled: true

    contentItem: Label {
        text: button.text
        strong: true
        color: Theme.on_accent
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        radius: height / 2
        color: Theme.accent

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: "white"
            opacity: button.down ? 0.2 : button.hovered ? 0.12 : 0

            Behavior on opacity {
                NumberAnimation { duration: Theme.quick }
            }
        }
    }
}
