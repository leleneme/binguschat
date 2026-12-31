// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat

// The open video over the whole window, which fills the screen.
VideoSurface {
    id: screen

    readonly property int step: 5000

    focus: true

    Accessible.role: Accessible.Pane
    Accessible.name: qsTrId("video.video")

    Keys.onPressed: event => {
        screen.wake();

        if (event.key === Qt.Key_Escape || event.key === Qt.Key_F)
            screen.player.full_screen = false;
        else if (event.key === Qt.Key_Space || event.key === Qt.Key_K)
            screen.player.toggle();
        else if (event.key === Qt.Key_Left)
            screen.player.seek(screen.player.position - screen.step);
        else if (event.key === Qt.Key_Right)
            screen.player.seek(screen.player.position + screen.step);
        else if (event.key === Qt.Key_Up)
            screen.player.volume += 0.1;
        else if (event.key === Qt.Key_Down)
            screen.player.volume -= 0.1;
        else if (event.key === Qt.Key_M)
            screen.player.muted = !screen.player.muted;
        else
            return;

        event.accepted = true;
    }
}
