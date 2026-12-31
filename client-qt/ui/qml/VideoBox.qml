// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat
import Binguschat.Design

// A video playing in its message. The stage handles the pointer over the picture, as for any
// attachment, and leaves it to the controls over them.
FocusScope {
    id: box

    required property VideoPlayer player

    property bool hovered: false

    readonly property alias controls: controls

    // Over the picture or its controls. Going from one to the other leaves the first before it enters
    // the second, so leaving counts only once both have settled.
    readonly property bool pointed: hovered || controls_hover.hovered
    property bool lingering: false

    onPointedChanged: Qt.callLater(settle)

    function settle() {
        lingering = pointed
    }

    // Tab goes through the controls and on, not back to the message as the stage would have it.
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) {
            const next = Window.activeFocusItem.nextItemInFocusChain(event.key === Qt.Key_Tab)

            next.forceActiveFocus(event.key === Qt.Key_Tab ? Qt.TabFocusReason : Qt.BacktabFocusReason)
            event.accepted = true
        }
    }

    VideoItem {
        id: video

        anchors.fill: parent
        visible: !box.player.full_screen
        radius: Theme.radius_small

        Component.onCompleted: box.player.attach_video(video)
    }

    Rectangle {
        anchors.centerIn: parent
        visible: box.player.loading
        width: Theme.control_large
        height: width
        radius: width / 2
        color: Theme.scrim

        Spinner {
            anchors.centerIn: parent
            ink: Theme.on_scrim
        }
    }

    Rectangle {
        anchors.centerIn: parent
        visible: box.player.error !== ""
        width: Math.min(parent.width - 2 * Theme.space_1, error_label.implicitWidth)
        height: error_label.height
        radius: Theme.radius_small
        color: Theme.scrim

        Label {
            id: error_label

            width: parent.width
            padding: Theme.space_2
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: Theme.on_scrim
            text: box.player.error
        }
    }

    VideoControls {
        id: controls

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.space_1
        opacity: box.pointed || box.lingering || box.activeFocus || !box.player.playing ? 1 : 0
        visible: opacity > 0 && !box.player.full_screen
        player: box.player

        HoverHandler {
            id: controls_hover
        }
    }
}
