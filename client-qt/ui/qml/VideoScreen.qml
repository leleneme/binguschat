// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat

// The open video over the whole window, which fills the screen.
VideoSurface {
    id: screen

    focus: true

    Accessible.role: Accessible.Pane
    Accessible.name: qsTrId("video.video")

    // The ring goes with the controls.
    onRestingChanged: {
        if (resting)
            controls.current = -1;
    }

    Keys.onPressed: event => {
        const targets = screen.controls.targets();
        const target = targets[screen.controls.current] ?? null;

        screen.wake();

        if (event.key === Qt.Key_Escape || event.key === Qt.Key_F)
            screen.player.full_screen = false;
        else if (event.key === Qt.Key_Tab && !(event.modifiers & Qt.ShiftModifier))
            screen.controls.current = (screen.controls.current + 1) % targets.length;
        else if (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab)
            screen.controls.current = target ? (screen.controls.current + targets.length - 1) % targets.length : targets.length - 1;
        else if (target && (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter))
            screen.controls.activate(target);
        else if (target && (event.key === Qt.Key_Left || event.key === Qt.Key_Right) && screen.controls.adjust(target, event.key === Qt.Key_Left ? -1 : 1))
            screen.wake();
        else if (event.key === Qt.Key_Space || event.key === Qt.Key_K)
            screen.player.toggle();
        else if (event.key === Qt.Key_Left)
            screen.controls.skip(-1);
        else if (event.key === Qt.Key_Right)
            screen.controls.skip(1);
        else if (event.key === Qt.Key_Up)
            screen.controls.change_volume(1);
        else if (event.key === Qt.Key_Down)
            screen.controls.change_volume(-1);
        else if (event.key === Qt.Key_M)
            screen.player.muted = !screen.player.muted;
        else
            return;

        event.accepted = true;
    }
}
