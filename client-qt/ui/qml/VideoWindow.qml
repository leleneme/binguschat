// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat
import Binguschat.Design

Item {
    id: window

    required property VideoPlayer player

    // How long the controls stay after the mouse stops.
    readonly property int linger: 2500

    property bool active: false

    focus: true

    Keys.onEscapePressed: window.player.leave_full_screen()
    Keys.onSpacePressed: window.player.toggle()

    function wake() {
        active = true
        idle.restart()
    }

    Timer {
        id: idle

        interval: window.linger
        onTriggered: {
            if (controls_hover.hovered) {
                restart()
            } else {
                window.active = false
            }
        }
    }

    VideoItem {
        id: video

        anchors.fill: parent

        Component.onCompleted: window.player.attach_video(video)
    }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: controls.visible ? Qt.ArrowCursor : Qt.BlankCursor
        onPositionChanged: window.wake()
        onPressed: window.wake()
        onClicked: window.player.toggle()
    }

    VideoControls {
        id: controls

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.space_3
        opacity: window.active || !window.player.playing ? 1 : 0
        visible: opacity > 0
        player: window.player

        HoverHandler {
            id: controls_hover
        }
    }
}
