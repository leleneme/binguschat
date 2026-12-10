// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import Binguschat
import Binguschat.Design

// A picture over the whole window on a dark backdrop. It opens fitted, and a click zooms it to
// actual size around the pointer (twice that when it already fits whole) and back; Ctrl and the
// wheel, or a pinch, zoom step by step. While zoomed, dragging or the wheel pans. Zooming glides;
// panning follows the pointer. Escape, the close button or a click outside the picture closes it.
Item {
    id: root

    required property PictureView view

    // Room kept around a fitted picture; the toolbar sits in the top of it.
    readonly property real margin: Theme.space_6 + Theme.space_5
    readonly property real max_zoom: 8
    readonly property real step: 1.25

    // A press that moves less than this is a click.
    readonly property real slop: Theme.space_1

    readonly property bool ready: still.status === Image.Ready || moving.status === Image.Ready
    readonly property size natural: !ready ? Qt.size(0, 0)
        : view.animated ? Qt.size(moving.implicitWidth, moving.implicitHeight)
        : Qt.size(still.implicitWidth, still.implicitHeight)

    readonly property real fit_zoom: natural.width <= 0 || natural.height <= 0 ? 1
        : Math.min(1, Math.max(1, width - 2 * margin) / natural.width, Math.max(1, height - 2 * margin) / natural.height)

    // The picture's scale and its top left corner; changes glide while `glide` is set.
    property real zoom: 1
    property real picture_x: 0
    property real picture_y: 0
    property bool glide: false

    // Shown larger than fitted, by the person's choice: it stays so when the window is resized.
    property bool magnified: false
    readonly property bool zoomed: ready && magnified

    // From 0, closed, to 1, open.
    property real shown: 0
    property bool closing: false

    focus: true

    Binding { target: root.view; property: "loaded"; value: root.ready }
    Binding { target: root.view; property: "zoomed"; value: root.zoomed }
    Binding { target: root.view; property: "scale"; value: root.zoom }

    Component.onCompleted: opening.start()

    Keys.onEscapePressed: root.dismiss()

    onWidthChanged: root.refit()
    onHeightChanged: root.refit()

    // Once the bindings that hang on the picture's size have all caught up.
    onFit_zoomChanged: Qt.callLater(root.refit)
    onNaturalChanged: Qt.callLater(root.refit)

    Behavior on zoom {
        enabled: root.glide
        NumberAnimation { duration: Theme.glide; easing.type: Theme.easing }
    }

    Behavior on picture_x {
        enabled: root.glide
        NumberAnimation { duration: Theme.glide; easing.type: Theme.easing }
    }

    Behavior on picture_y {
        enabled: root.glide
        NumberAnimation { duration: Theme.glide; easing.type: Theme.easing }
    }

    NumberAnimation {
        id: opening

        target: root
        property: "shown"
        to: 1
        duration: Theme.glide
        easing.type: Theme.easing
    }

    SequentialAnimation {
        id: closing_animation

        NumberAnimation {
            target: root
            property: "shown"
            to: 0
            duration: Theme.quick
            easing.type: Easing.InCubic
        }

        ScriptAction {
            script: root.view.close()
        }
    }

    function dismiss() {
        if (closing) {
            return;
        }

        closing = true;
        opening.stop();
        closing_animation.start();
    }

    // Where a picture `extent` long goes along a side `room` long: centered when it fits, else kept
    // covering the side.
    function place(offset, extent, room) {
        return extent <= room ? (room - extent) / 2 : Math.max(room - extent, Math.min(0, offset));
    }

    function settle(scale, x, y, smooth) {
        glide = smooth;
        magnified = scale > fit_zoom + 0.001;
        zoom = scale;
        picture_x = place(x, natural.width * scale, width);
        picture_y = place(y, natural.height * scale, height);
    }

    function fit(smooth) {
        settle(fit_zoom, (width - natural.width * fit_zoom) / 2, (height - natural.height * fit_zoom) / 2, smooth);
    }

    function refit() {
        if (!ready) {
            return;
        }

        if (magnified) {
            settle(zoom, picture_x, picture_y, false);
        } else {
            fit(false);
        }
    }

    // Zooms to `scale`, keeping the point of the picture under `at` where it is.
    function zoom_at(at, scale, smooth) {
        const target = Math.min(max_zoom, scale);

        if (target <= fit_zoom + 0.001) {
            fit(smooth);
            return;
        }

        const under_x = (at.x - picture_x) / zoom;
        const under_y = (at.y - picture_y) / zoom;
        settle(target, at.x - under_x * target, at.y - under_y * target, smooth);
    }

    function toggle(at) {
        if (zoomed) {
            fit(true);
        } else {
            zoom_at(at, fit_zoom >= 1 ? 2 : 1, true);
        }
    }

    function on_picture(point) {
        const box = ready ? picture : loading;
        return point.x >= box.x && point.x < box.x + box.width && point.y >= box.y && point.y < box.y + box.height;
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.scrim
        opacity: root.shown
    }

    Item {
        id: picture

        x: root.picture_x
        y: root.picture_y
        width: root.natural.width * root.zoom
        height: root.natural.height * root.zoom
        opacity: root.shown
        scale: 0.94 + 0.06 * root.shown

        Image {
            id: still

            anchors.fill: parent
            visible: !root.view.animated
            source: root.view.animated ? "" : root.view.source
            asynchronous: true
            autoTransform: true
            smooth: true
            mipmap: true
            cache: false

            onStatusChanged: {
                if (status === Image.Error) {
                    root.view.failed();
                }
            }
        }

        AnimatedImage {
            id: moving

            anchors.fill: parent
            visible: root.view.animated
            source: root.view.animated ? root.view.source : ""
            asynchronous: true
            smooth: true
            cache: false

            onStatusChanged: {
                if (status === Image.Error) {
                    root.view.failed();
                }
            }
        }
    }

    Rectangle {
        id: loading

        readonly property size wanted: root.view.expected_size.width > 0 ? root.view.expected_size : Qt.size(Theme.preview_width, Theme.preview_height)
        readonly property real fit: Math.min(1, Math.max(1, root.width - 2 * root.margin) / wanted.width, Math.max(1, root.height - 2 * root.margin) / wanted.height)

        visible: !root.ready
        width: wanted.width * fit
        height: wanted.height * fit
        x: (root.width - width) / 2
        y: (root.height - height) / 2
        radius: Theme.radius_small
        color: Qt.alpha(Theme.on_scrim, Theme.hover_tint)
        opacity: root.shown

        Column {
            anchors.centerIn: parent
            width: parent.width - 2 * Theme.space_4
            spacing: Theme.space_2

            Spinner {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: root.view.error === ""
                ink: Theme.on_scrim
            }

            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Theme.on_scrim
                text: root.view.error === "" ? qsTr("Loading…") : root.view.error
            }
        }
    }

    MouseArea {
        id: pointer

        property bool dragged: false
        property bool pressed_on_picture: false
        property point press_point
        property real press_left
        property real press_top

        anchors.fill: parent
        hoverEnabled: true

        Component.onCompleted: root.view.watch_cursor(pointer)

        function hover(point) {
            root.view.pointer = dragged ? "drag"
                : root.ready && root.on_picture(point) ? (root.zoomed ? "zoom-out" : "zoom-in")
                : "";
        }

        onPressed: mouse => {
            dragged = false;
            pressed_on_picture = root.on_picture(Qt.point(mouse.x, mouse.y));
            press_point = Qt.point(mouse.x, mouse.y);
            press_left = root.picture_x;
            press_top = root.picture_y;
        }

        onPositionChanged: mouse => {
            if (pressed && root.zoomed) {
                const dx = mouse.x - press_point.x;
                const dy = mouse.y - press_point.y;

                if (dragged || Math.abs(dx) + Math.abs(dy) >= root.slop) {
                    dragged = true;
                    root.settle(root.zoom, press_left + dx, press_top + dy, false);
                }
            }

            hover(Qt.point(mouse.x, mouse.y));
        }

        onReleased: mouse => {
            const was_dragged = dragged;
            dragged = false;

            if (!was_dragged) {
                if (!pressed_on_picture) {
                    root.dismiss();
                    return;
                }

                if (root.ready) {
                    root.toggle(Qt.point(mouse.x, mouse.y));
                }
            }

            hover(Qt.point(mouse.x, mouse.y));
        }

        onExited: root.view.pointer = ""

        onWheel: wheel => {
            const at = Qt.point(wheel.x, wheel.y);

            if (root.ready && (wheel.modifiers & Qt.ControlModifier)) {
                const notches = wheel.angleDelta.y / 120;

                if (notches !== 0) {
                    root.zoom_at(at, root.zoom * Math.pow(root.step, notches), true);
                }
            } else if (root.zoomed) {
                const dx = wheel.pixelDelta.x !== 0 || wheel.pixelDelta.y !== 0 ? wheel.pixelDelta.x : wheel.angleDelta.x / 2;
                const dy = wheel.pixelDelta.x !== 0 || wheel.pixelDelta.y !== 0 ? wheel.pixelDelta.y : wheel.angleDelta.y / 2;
                root.settle(root.zoom, root.picture_x + dx, root.picture_y + dy, false);
            }

            hover(at);
        }
    }

    PinchHandler {
        property real start_zoom: 1

        target: null
        enabled: root.ready

        onActiveChanged: start_zoom = root.zoom
        onActiveScaleChanged: root.zoom_at(centroid.position, start_zoom * activeScale, false)
    }

    Label {
        anchors.left: parent.left
        anchors.leftMargin: Theme.space_4
        anchors.right: buttons.left
        anchors.rightMargin: Theme.space_4
        anchors.verticalCenter: buttons.verticalCenter
        opacity: root.shown
        color: Qt.alpha(Theme.on_scrim, 0.7)
        text: root.view.caption
    }

    Row {
        id: buttons

        anchors.right: parent.right
        anchors.rightMargin: Theme.space_4
        anchors.top: parent.top
        anchors.topMargin: Theme.space_4
        spacing: Theme.space_2
        opacity: root.shown

        IconButton {
            variant: "overlay"
            icon_name: "download"
            tip: qsTr("Download")
            available: root.view.can_save
            onActivated: root.view.save()
        }

        IconButton {
            variant: "overlay"
            icon_name: "x"
            tip: qsTr("Close (Esc)")
            onActivated: root.dismiss()
        }
    }

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.space_5
        width: toast.implicitWidth + 2 * Theme.space_4
        height: toast.implicitHeight + 2 * Theme.space_2
        radius: Theme.radius_small
        color: Theme.scrim
        opacity: root.view.toast !== "" ? 1 : 0
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.quick }
        }

        Label {
            id: toast

            anchors.centerIn: parent
            color: Theme.on_scrim
            text: root.view.toast
        }
    }
}
