// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// A slider over a live level, like a microphone's: the level fills the bar, quiet while it is below
// the slider's value and in the speaking color above it. `automatic` has no value to set: the whole
// level is quiet or speaking, as `open` says, and the handle is gone. `value_text` shows over the
// handle while it is dragged.
T.Slider {
    id: slider

    property real level: from
    property bool open: false
    property bool automatic: false
    property string value_text

    readonly property real track_height: 8
    readonly property real handle_size: 18
    readonly property real level_width: Math.max(0, Math.min(1, (level - from) / (to - from))) * availableWidth

    implicitWidth: 240
    implicitHeight: handle_size + Theme.space_1
    leftPadding: handle_size / 2
    rightPadding: handle_size / 2
    stepSize: 1
    snapMode: T.Slider.SnapAlways
    hoverEnabled: true
    focusPolicy: automatic ? Qt.NoFocus : Qt.TabFocus
    enabled: !automatic

    Keys.onPressed: event => {
        if (event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) {
            slider.value += (event.key === Qt.Key_PageUp ? 10 : -10)
            slider.moved()
            event.accepted = true
        }
    }

    background: Item {
        x: slider.leftPadding
        width: slider.availableWidth
        height: slider.height

        Rectangle {
            id: track

            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: slider.track_height
            radius: height / 2
            color: Qt.alpha(Theme.text, 0.2)

            Rectangle {
                width: slider.level_width
                height: parent.height
                radius: parent.radius
                color: Theme.speaking
            }

            Item {
                width: slider.automatic ? (slider.open ? 0 : slider.level_width)
                    : Math.min(slider.level_width, slider.visualPosition * slider.availableWidth)
                height: parent.height
                clip: true

                Rectangle {
                    width: slider.level_width
                    height: parent.height
                    radius: track.radius
                    color: Theme.text_quiet
                }
            }
        }
    }

    handle: Rectangle {
        x: slider.leftPadding + slider.visualPosition * slider.availableWidth - width / 2
        y: (slider.height - height) / 2
        visible: !slider.automatic
        width: slider.handle_size
        height: width
        radius: width / 2
        color: Theme.accent
        border.width: Theme.border_width
        border.color: Theme.border_strong

        Tint {
            radius: parent.radius
            ink: "white"
            hovered: slider.hovered
            pressed: slider.pressed
        }

        FocusRing {
            visible: slider.visualFocus
            control_radius: parent.radius
        }

        ToolTip {
            visible: slider.pressed && slider.value_text !== ""
            text: slider.value_text
        }
    }
}
