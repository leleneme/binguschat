// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// A round button with an icon. One that is not `available` still shows its tip, which should say
// why, and ignores clicks: use `activated` rather than `clicked`.
T.AbstractButton {
    id: button

    property string icon_name
    property int icon_size: Theme.icon_size
    property color ink: Theme.text
    property color fill: "transparent"
    property string tip
    property bool available: true

    signal activated

    implicitWidth: Theme.control_height
    implicitHeight: Theme.control_height
    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    opacity: available ? 1 : 0.4

    onClicked: {
        if (available) {
            activated()
        }
    }

    background: Rectangle {
        radius: height / 2
        color: button.fill

        Behavior on color {
            ColorAnimation { duration: Theme.quick }
        }

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: button.ink
            opacity: !button.available ? 0 : button.down ? 0.16 : button.hovered ? 0.08 : 0

            Behavior on opacity {
                NumberAnimation { duration: Theme.quick }
            }
        }
    }

    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            name: button.icon_name
            size: button.icon_size
            color: button.ink
        }
    }

    ToolTip {
        text: button.tip
        visible: button.hovered && button.tip !== ""
    }
}
