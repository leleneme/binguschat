// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// A setting that is on or off and takes effect at once.
T.Switch {
    id: toggle

    implicitWidth: implicitIndicatorWidth + (text === "" ? 0 : spacing + implicitContentWidth)
    implicitHeight: Math.max(implicitIndicatorHeight, implicitContentHeight)
    spacing: Theme.space_2
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    opacity: enabled ? 1 : Theme.unavailable_opacity

    indicator: Rectangle {
        x: 0
        y: (toggle.height - height) / 2
        implicitWidth: 34
        implicitHeight: 20
        radius: height / 2
        color: toggle.checked ? Theme.accent : Qt.alpha(Theme.text, 0.2)

        Behavior on color {
            ColorAnimation { duration: Theme.quick }
        }

        Rectangle {
            x: toggle.checked ? parent.width - width - 2 : 2
            anchors.verticalCenter: parent.verticalCenter
            width: 16
            height: 16
            radius: 8
            color: "white"

            Behavior on x {
                NumberAnimation { duration: Theme.quick; easing.type: Theme.easing }
            }
        }

        Tint {
            radius: parent.radius
            ink: Theme.text
            hovered: toggle.hovered
            pressed: toggle.down
        }

        FocusRing {
            visible: toggle.visualFocus
            control_radius: parent.radius
        }
    }

    contentItem: Label {
        leftPadding: toggle.indicator.width + toggle.spacing
        verticalAlignment: Text.AlignVCenter
        text: toggle.text
    }
}
