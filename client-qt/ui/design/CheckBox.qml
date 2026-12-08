// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// A choice that is on or off, among others that can be on together.
T.CheckBox {
    id: box

    implicitWidth: implicitIndicatorWidth + (text === "" ? 0 : spacing + implicitContentWidth)
    implicitHeight: Math.max(implicitIndicatorHeight, implicitContentHeight)
    spacing: Theme.space_2
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    opacity: enabled ? 1 : Theme.unavailable_opacity

    indicator: Rectangle {
        x: 0
        y: (box.height - height) / 2
        implicitWidth: 18
        implicitHeight: 18
        radius: 4
        color: box.checked ? Theme.accent : Theme.field
        border.width: box.checked ? 0 : Theme.border_width
        border.color: Theme.border_strong

        Behavior on color {
            ColorAnimation { duration: Theme.quick }
        }

        Icon {
            anchors.centerIn: parent
            visible: box.checked
            name: "check"
            size: 14
            color: Theme.on_accent
        }

        Tint {
            radius: parent.radius
            ink: box.checked ? "white" : Theme.text
            hovered: box.hovered
            pressed: box.down
        }

        FocusRing {
            visible: box.visualFocus
            control_radius: parent.radius
        }
    }

    contentItem: Label {
        leftPadding: box.indicator.width + box.spacing
        verticalAlignment: Text.AlignVCenter
        text: box.text
    }
}
