// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// A horizontal slider: the part up to the handle filled with its ink, the rest faint.
T.Slider {
    id: slider

    property color ink: Theme.accent

    implicitWidth: 96
    implicitHeight: 24
    hoverEnabled: true
    focusPolicy: Qt.TabFocus

    background: Item {
        x: slider.leftPadding
        width: slider.availableWidth
        height: slider.height

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: 4
            radius: 2
            color: slider.ink
            opacity: 0.3
        }

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: slider.visualPosition * parent.width
            height: 4
            radius: 2
            color: slider.ink
        }
    }

    handle: Rectangle {
        x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
        y: (slider.height - height) / 2
        width: slider.pressed || slider.hovered ? 14 : 12
        height: width
        radius: width / 2
        color: slider.ink

        Behavior on width {
            NumberAnimation { duration: Theme.quick }
        }

        FocusRing {
            visible: slider.visualFocus
            control_radius: parent.radius
        }
    }
}
