// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T

// A few choices side by side, one of them chosen, for when they are short and all worth seeing at
// once. The chosen one is lifted out of the track and slides to the next choice. Each choice is as
// wide as the widest; the arrow keys move between them.
T.Control {
    id: control

    property var model: []
    property int current_index: 0

    // Set when the person picks a choice; `current_index` is already the new one.
    signal chosen(int index)

    readonly property int count: model.length
    readonly property real segment_width: count > 0 ? width / count : 0

    implicitWidth: Math.max(1, count) * widest.width + 2 * Theme.space_1
    implicitHeight: Theme.control_medium
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    opacity: enabled ? 1 : Theme.unavailable_opacity

    Keys.onLeftPressed: control.choose(Math.max(0, control.current_index - 1))
    Keys.onRightPressed: control.choose(Math.min(control.count - 1, control.current_index + 1))

    function choose(index) {
        if (index !== current_index && index >= 0 && index < count) {
            current_index = index
            chosen(index)
        }
    }

    // The widest label, which every choice is sized from.
    TextMetrics {
        id: widest_text

        font.pixelSize: Theme.text_body
        font.weight: Font.DemiBold
        text: control.model.reduce((longest, entry) => String(entry).length > longest.length ? String(entry) : longest, "")
    }

    Item {
        id: widest

        width: widest_text.advanceWidth + 2 * Theme.space_4
    }

    Rectangle {
        id: track

        anchors.fill: parent
        radius: height / 2
        color: Theme.tile

        FocusRing {
            visible: control.visualFocus
            control_radius: parent.radius
        }
    }

    Rectangle {
        id: thumb

        readonly property real inner: (control.width - 2 * Theme.space_1) / Math.max(1, control.count)

        visible: control.count > 0 && control.current_index >= 0
        x: Theme.space_1 + inner * control.current_index
        y: Theme.space_1
        width: inner
        height: control.height - 2 * Theme.space_1
        radius: height / 2
        color: Theme.surface_raised
        border.width: Theme.border_width
        border.color: Theme.border_strong

        Behavior on x {
            NumberAnimation { duration: Theme.glide; easing.type: Theme.easing }
        }
    }

    Row {
        x: Theme.space_1
        y: Theme.space_1

        Repeater {
            model: control.model

            delegate: MouseArea {
                id: segment

                required property var modelData
                required property int index

                readonly property bool current: control.current_index === index

                width: thumb.inner
                height: control.height - 2 * Theme.space_1
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    control.forceActiveFocus(Qt.MouseFocusReason)
                    control.choose(index)
                }

                Rectangle {
                    anchors.fill: parent
                    radius: height / 2
                    visible: !segment.current
                    color: Theme.text
                    opacity: segment.pressed ? Theme.press_tint : segment.containsMouse ? Theme.hover_tint : 0
                }

                Label {
                    anchors.centerIn: parent
                    width: Math.min(implicitWidth, parent.width - 2 * Theme.space_2)
                    horizontalAlignment: Text.AlignHCenter
                    text: segment.modelData
                    strong: true
                    quiet: !segment.current
                    color: segment.current ? Theme.text : Theme.text_quiet
                }
            }
        }
    }
}
