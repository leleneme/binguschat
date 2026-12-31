// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtMultimedia
import Binguschat
import Binguschat.Design

// The open video with its controls, which hide while it plays and the pointer rests.
Item {
    id: surface

    required property VideoPlayer player
    property bool can_save: false

    readonly property alias controls: bar

    // Keeps the controls shown.
    property bool held: false

    readonly property bool resting: !held && player.playing && !player.waiting && !awake && !controls_hover.hovered
    property bool awake: true

    signal save_requested
    signal menu_requested(point at)

    function wake() {
        awake = true;
        idle.restart();
    }

    function show_video() {
        if (visible)
            player.attach(output.videoSink);
        else
            player.detach(output.videoSink);
    }

    onVisibleChanged: show_video()
    Component.onCompleted: {
        show_video();
        idle.start();
    }
    Component.onDestruction: player.detach(output.videoSink)

    Timer {
        id: idle

        interval: 2500
        onTriggered: surface.awake = false
    }

    Rectangle {
        anchors.fill: parent
        color: "black"
    }

    VideoOutput {
        id: output

        anchors.fill: parent
        visible: surface.player.error === ""
        fillMode: VideoOutput.PreserveAspectFit
    }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: surface.player.full_screen && surface.resting ? Qt.BlankCursor : Qt.ArrowCursor
        onPositionChanged: surface.wake()
        onExited: surface.awake = false

        onClicked: mouse => {
            if (mouse.button === Qt.RightButton)
                surface.menu_requested(mapToItem(null, mouse.x, mouse.y));
            else
                surface.player.toggle();
        }

        onDoubleClicked: mouse => {
            if (mouse.button === Qt.LeftButton)
                surface.player.full_screen = !surface.player.full_screen;
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: Theme.control_large
        height: width
        radius: width / 2
        color: Theme.scrim
        visible: surface.player.error === "" && (surface.player.waiting || !surface.player.playing)

        Spinner {
            anchors.centerIn: parent
            visible: surface.player.waiting
            ink: Theme.on_scrim
        }

        Icon {
            anchors.centerIn: parent
            visible: !surface.player.waiting
            size: Theme.icon_medium
            color: Theme.on_scrim
            name: "play"
        }
    }

    Label {
        anchors.fill: parent
        anchors.margins: Theme.space_3
        anchors.bottomMargin: bar.height + Theme.space_1
        visible: surface.player.error !== ""
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.Wrap
        elide: Text.ElideRight
        color: Theme.on_scrim
        text: surface.player.error
    }

    VideoControls {
        id: bar

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        player: surface.player
        can_save: surface.can_save
        opacity: surface.resting ? 0 : 1
        visible: opacity > 0
        onSave_requested: surface.save_requested()

        Behavior on opacity {
            NumberAnimation { duration: Theme.quick }
        }

        HoverHandler {
            id: controls_hover
        }
    }
}
