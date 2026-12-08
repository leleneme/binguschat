// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick

// The ring around a control that has keyboard focus. Give it the control's radius; it grows by the
// gap it leaves.
Rectangle {
    property real control_radius: 0

    readonly property int gap: 2

    anchors.fill: parent
    anchors.margins: -(gap + Theme.focus_width)
    radius: control_radius + gap + Theme.focus_width
    color: "transparent"
    border.color: Theme.accent
    border.width: Theme.focus_width
}
