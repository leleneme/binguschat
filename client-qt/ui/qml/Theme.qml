// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma Singleton

import QtQuick
import Binguschat

// The design tokens every QML view takes its looks from. Colors follow the widget theme; each has
// one job.
QtObject {
    // The ground views sit on, and what sits raised on it.
    readonly property color surface: Colors.content
    readonly property color raised: Colors.raised
    readonly property color line: Colors.line_soft

    readonly property color text: Colors.text
    readonly property color text_quiet: Colors.text_2

    // The main action, and what is drawn on it.
    readonly property color accent: Colors.accent
    readonly property color on_accent: "white"

    // Ending something: leaving a call.
    readonly property color danger: Colors.badge

    // A muted microphone.
    readonly property color warning: Colors.error

    readonly property color speaking: Colors.online

    // A call's tiles, before video covers them.
    readonly property color tile: Colors.dark ? "#26272a" : "#e9ebef"

    // Controls and labels over video, which can be any color.
    readonly property color scrim: Qt.rgba(0, 0, 0, 0.62)
    readonly property color on_scrim: "white"

    readonly property int space_1: 4
    readonly property int space_2: 8
    readonly property int space_3: 12
    readonly property int space_4: 16
    readonly property int space_5: 24
    readonly property int space_6: 32

    readonly property int radius_small: 6
    readonly property int radius_large: 12

    readonly property int text_small: 12
    readonly property int text_body: 14
    readonly property int text_title: 20

    readonly property int control_height: 40
    readonly property int icon_size: 20

    // Feedback on hover and state, and things moving to a new place.
    readonly property int quick: 120
    readonly property int glide: 240
    readonly property int easing: Easing.OutCubic
}
