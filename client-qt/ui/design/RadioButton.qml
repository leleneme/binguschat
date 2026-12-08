// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// One choice among several, of which only one can be on.
T.RadioButton {
    id: radio

    implicitWidth: implicitIndicatorWidth + (text === "" ? 0 : spacing + implicitContentWidth)
    implicitHeight: Math.max(implicitIndicatorHeight, implicitContentHeight)
    spacing: Theme.space_2
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    opacity: enabled ? 1 : Theme.unavailable_opacity

    indicator: Rectangle {
        x: 0
        y: (radio.height - height) / 2
        implicitWidth: 18
        implicitHeight: 18
        radius: 9
        color: radio.checked ? Theme.accent : Theme.field
        border.width: radio.checked ? 0 : Theme.border_width
        border.color: Theme.border_strong

        Rectangle {
            anchors.centerIn: parent
            visible: radio.checked
            width: 6
            height: 6
            radius: 3
            color: Theme.on_accent
        }

        Tint {
            radius: parent.radius
            ink: radio.checked ? "white" : Theme.text
            hovered: radio.hovered
            pressed: radio.down
        }

        FocusRing {
            visible: radio.visualFocus
            control_radius: parent.radius
        }
    }

    contentItem: Label {
        leftPadding: radio.indicator.width + radio.spacing
        verticalAlignment: Text.AlignVCenter
        text: radio.text
    }
}
