// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat
import Binguschat.Design

// A watched screen in a window of its own. The controls fade in while the mouse moves and out a
// moment after it stops, unless it rests on them; full screen also hides the pointer then. A double
// click toggles full screen, and Escape leaves it.
Item {
    id: window

    required property ScreenWatch watch

    // How long the controls stay after the mouse stops.
    readonly property int linger: 2500

    property bool active: false

    focus: true

    Keys.onEscapePressed: window.watch.leave_full_screen()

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

        Component.onCompleted: window.watch.attach_video(video)
    }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: window.watch.full_screen && !window.active ? Qt.BlankCursor : Qt.ArrowCursor
        onPositionChanged: window.wake()
        onPressed: window.wake()
        onDoubleClicked: window.watch.toggle_full_screen()
    }

    ScreenControls {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.space_3
        opacity: window.active ? 1 : 0
        visible: opacity > 0
        volume: window.watch.volume
        sound_muted: window.watch.sound_muted
        full_screen: window.watch.full_screen
        can_pop_out: false
        can_stop: false

        onSound_toggled: window.watch.toggle_sound()
        onVolume_moved: volume => window.watch.set_volume(volume)
        onFull_screen_requested: window.watch.toggle_full_screen()

        Behavior on opacity {
            NumberAnimation { duration: Theme.quick }
        }

        HoverHandler {
            id: controls_hover
        }
    }
}
