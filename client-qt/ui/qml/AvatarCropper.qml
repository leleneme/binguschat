// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// Edit Image: the chosen picture under a square frame shaped like the avatar it becomes. Dragging,
// or the arrow keys, moves the picture; the wheel, a pinch, + and - or the slider zoom it, gliding
// around the frame's middle. It always covers the frame. Apply uploads the square; Cancel, Escape
// or closing leaves the avatar as it was.
Dialog {
    id: dialog

    required property SettingsDialog settings

    readonly property size picture: settings.crop_size
    readonly property real max_zoom: 5
    readonly property real zoom_step: 1.15

    // Arrow keys move the picture this far on screen; with Shift, five times as far.
    readonly property real key_step: Theme.space_1

    // How far the picture is enlarged, and the point of it, from its middle, under the frame's
    // middle. `zoom` glides to `target_zoom`.
    property real target_zoom: 1
    property real zoom: 1
    property real center_x: 0
    property real center_y: 0
    property bool glide: true

    property bool applied: false

    width: Theme.dialog_width + Theme.space_6
    title: qsTr("Edit Image")
    closePolicy: T.Popup.CloseOnEscape

    Behavior on zoom {
        enabled: dialog.glide
        NumberAnimation { duration: Theme.glide; easing.type: Theme.easing }
    }

    onAboutToShow: {
        applied = false
        glide = false
        target_zoom = 1
        zoom = 1
        center_x = 0
        center_y = 0
        glide = true
    }

    onOpened: stage.forceActiveFocus(Qt.OtherFocusReason)

    onClosed: {
        if (!applied) {
            settings.cancel_crop()
        }
    }

    // The frame's side on screen, and screen pixels per picture pixel at `scale_zoom`.
    function scale_at(scale_zoom) {
        const short_side = Math.max(1, Math.min(picture.width, picture.height))
        return stage.frame_side / short_side * scale_zoom
    }

    // Keeps the point under the frame's middle where the picture still covers the frame at `at_zoom`.
    function clamp(x, y, at_zoom) {
        const covered = stage.frame_side / scale_at(at_zoom)
        const room_x = Math.max(0, (picture.width - covered) / 2)
        const room_y = Math.max(0, (picture.height - covered) / 2)
        center_x = Math.max(-room_x, Math.min(room_x, x))
        center_y = Math.max(-room_y, Math.min(room_y, y))
    }

    function set_zoom(value, smooth) {
        glide = smooth
        target_zoom = Math.max(1, Math.min(max_zoom, value))
        zoom = target_zoom
        clamp(center_x, center_y, target_zoom)
        glide = true
    }

    // Moves the picture by `dx`, `dy` on screen.
    function move_by(dx, dy) {
        const scale = scale_at(target_zoom)
        clamp(center_x - dx / scale, center_y - dy / scale, target_zoom)
    }

    function apply() {
        const side = stage.frame_side / scale_at(target_zoom)
        applied = true
        settings.apply_crop(Qt.rect(picture.width / 2 + center_x - side / 2, picture.height / 2 + center_y - side / 2, side, side))
        close()
    }

    contentItem: ColumnLayout {
        spacing: Theme.space_3

        Item {
            id: stage

            readonly property real frame_side: Math.max(1, Math.min(width, height) - 2 * Theme.space_6)
            readonly property real ratio: dialog.scale_at(dialog.zoom)

            Layout.fillWidth: true
            Layout.preferredHeight: width
            clip: true
            focus: true

            Keys.onPressed: event => {
                const step = dialog.key_step * (event.modifiers & Qt.ShiftModifier ? 5 : 1)

                switch (event.key) {
                case Qt.Key_Left: dialog.move_by(step, 0); break
                case Qt.Key_Right: dialog.move_by(-step, 0); break
                case Qt.Key_Up: dialog.move_by(0, step); break
                case Qt.Key_Down: dialog.move_by(0, -step); break
                case Qt.Key_Plus:
                case Qt.Key_Equal: dialog.set_zoom(dialog.target_zoom * dialog.zoom_step, true); break
                case Qt.Key_Minus: dialog.set_zoom(dialog.target_zoom / dialog.zoom_step, true); break
                case Qt.Key_Return:
                case Qt.Key_Enter: dialog.apply(); break
                default: return
                }

                event.accepted = true
            }

            Rectangle {
                anchors.fill: parent
                radius: Theme.radius_small
                color: Theme.tile
            }

            Image {
                x: stage.width / 2 - (dialog.picture.width / 2 + dialog.center_x) * stage.ratio
                y: stage.height / 2 - (dialog.picture.height / 2 + dialog.center_y) * stage.ratio
                width: dialog.picture.width * stage.ratio
                height: dialog.picture.height * stage.ratio
                source: dialog.settings.crop_source
                cache: false
                smooth: true
                mipmap: true
            }

            // What is cut away, dimmed, around a hole with the avatar's rounded corners.
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer

                ShapePath {
                    fillColor: Theme.scrim
                    strokeColor: "transparent"
                    fillRule: ShapePath.OddEvenFill

                    PathRectangle {
                        width: stage.width
                        height: stage.height
                    }

                    PathRectangle {
                        x: (stage.width - stage.frame_side) / 2
                        y: (stage.height - stage.frame_side) / 2
                        width: stage.frame_side
                        height: stage.frame_side
                        radius: stage.frame_side * 0.25
                    }
                }
            }

            Rectangle {
                anchors.centerIn: parent
                width: stage.frame_side
                height: width
                radius: width * 0.25
                color: "transparent"
                border.width: Theme.focus_width
                border.color: Qt.alpha(Theme.on_scrim, 0.85)
            }

            MouseArea {
                id: area

                property point last

                anchors.fill: parent
                cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor

                onPressed: mouse => {
                    stage.forceActiveFocus(Qt.MouseFocusReason)
                    last = Qt.point(mouse.x, mouse.y)
                }

                onPositionChanged: mouse => {
                    dialog.move_by(mouse.x - last.x, mouse.y - last.y)
                    last = Qt.point(mouse.x, mouse.y)
                }

                onWheel: wheel => {
                    const notches = wheel.angleDelta.y / 120

                    if (notches !== 0) {
                        dialog.set_zoom(dialog.target_zoom * Math.pow(dialog.zoom_step, notches), true)
                    }
                }
            }

            PinchHandler {
                property real start_zoom: 1

                target: null
                onActiveChanged: start_zoom = dialog.target_zoom
                onActiveScaleChanged: dialog.set_zoom(start_zoom * activeScale, false)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space_2

            IconButton {
                icon_name: "zoom-out"
                tip: qsTr("Zoom Out")
                available: dialog.target_zoom > 1
                onActivated: dialog.set_zoom(dialog.target_zoom / dialog.zoom_step, true)
            }

            Slider {
                objectName: "crop_zoom"
                Layout.fillWidth: true
                from: 1
                to: dialog.max_zoom
                value: dialog.target_zoom
                onMoved: dialog.set_zoom(value, false)
            }

            IconButton {
                icon_name: "zoom-in"
                tip: qsTr("Zoom In")
                available: dialog.target_zoom < dialog.max_zoom
                onActivated: dialog.set_zoom(dialog.target_zoom * dialog.zoom_step, true)
            }
        }

        Label {
            Layout.fillWidth: true
            size: "small"
            quiet: true
            wrapMode: Text.Wrap
            text: qsTr("Drag to move the picture; scroll or use the slider to zoom.")
        }
    }

    footer: DialogButtons {
        Button {
            text: qsTr("Cancel")
            onActivated: dialog.close()
        }

        Button {
            objectName: "crop_apply"
            variant: "primary"
            text: qsTr("Apply")
            onActivated: dialog.apply()
        }
    }
}
