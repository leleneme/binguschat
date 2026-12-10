// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma Singleton

import QtQuick
import Binguschat.Design

// The design tokens every component and view takes its looks from. Nothing else names a color, a
// size or a duration. Colors follow the application's light or dark theme; each has one job.
QtObject {
    // Grounds: a view, the lists beside it, the guild rail at the edge, and what floats over them
    // (cards, menus, tips).
    readonly property color surface: Colors.content
    readonly property color surface_side: Colors.sidebar
    readonly property color surface_rail: Colors.rail
    readonly property color surface_raised: Colors.raised

    // Where text is typed.
    readonly property color field: Colors.dark ? Qt.tint(Colors.content, Qt.alpha("white", 0.04)) : Colors.content

    readonly property color border: Colors.line_soft
    readonly property color border_strong: Qt.alpha(Colors.text, 0.22)

    readonly property color text: Colors.text
    readonly property color text_quiet: Colors.text_2

    // The main action and what is chosen: checked, selected, focused.
    readonly property color accent: Colors.accent
    readonly property color on_accent: "white"
    readonly property color chosen: Qt.alpha(Colors.accent, Colors.dark ? 0.28 : 0.16)

    // Ending or destroying something, and counts that need attention.
    readonly property color danger: Colors.badge
    readonly property color on_danger: "white"

    // Something wrong or off: an error, a muted microphone.
    readonly property color alert: Colors.error

    readonly property color speaking: Colors.online

    // Links in text, and text selected in it.
    readonly property color link: Colors.accent
    readonly property color text_selection: Colors.select_bottom
    readonly property color on_text_selection: "white"

    // A message that mentions the user: a bar at its side over a tint.
    readonly property color mention: Colors.caution
    readonly property color mention_tint: Qt.alpha(Colors.caution, 0.15)

    readonly property color presence_online: Colors.online
    readonly property color presence_idle: Colors.caution
    readonly property color presence_busy: Colors.offline
    readonly property color presence_offline: Colors.text_2

    // A call's tiles, before video covers them.
    readonly property color tile: Colors.dark ? "#26272a" : "#e9ebef"

    // Behind anything over video, which can be any color, and behind a modal dialog.
    readonly property color scrim: Qt.rgba(0, 0, 0, 0.62)
    readonly property color on_scrim: "white"
    readonly property color backdrop: Qt.rgba(0, 0, 0, Colors.dark ? 0.5 : 0.3)

    readonly property color shadow: Qt.rgba(0, 0, 0, Colors.dark ? 0.5 : 0.18)

    // Hover and press tint a control with its own ink at these strengths.
    readonly property real hover_tint: 0.08

    // Hover over something large, like a message.
    readonly property real quiet_tint: 0.04
    readonly property real press_tint: 0.16
    readonly property real unavailable_opacity: 0.4

    readonly property int space_1: 4
    readonly property int space_2: 8
    readonly property int space_3: 12
    readonly property int space_4: 16
    readonly property int space_5: 24
    readonly property int space_6: 32

    readonly property int radius_small: 6
    readonly property int radius_large: 12

    // At most three of these on one screen.
    readonly property int text_small: 12
    readonly property int text_body: 14
    readonly property int text_heading: 16
    readonly property int text_title: 20

    readonly property int control_small: 28
    readonly property int control_medium: 36
    readonly property int control_large: 40

    // A row in a list: a channel, a member, a menu entry.
    readonly property int row_height: 32

    // The width of a dialog's content.
    readonly property int dialog_width: 400

    // The largest a panel floating over the view is, such as a channel's pins.
    readonly property int panel_width: 440
    readonly property int panel_height: 560

    // A person beside what they wrote, and the largest a picture is previewed.
    readonly property int avatar: 32
    readonly property int preview_width: 400
    readonly property int preview_height: 300

    readonly property int icon_small: 16
    readonly property int icon_medium: 20

    readonly property string font_mono: "Adwaita Mono"

    readonly property int focus_width: 2
    readonly property int border_width: 1

    // Feedback on hover and state, and things moving to a new place.
    readonly property int quick: 120
    readonly property int glide: 240
    readonly property int easing: Easing.OutCubic
}
