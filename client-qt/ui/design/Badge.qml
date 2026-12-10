// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick

// A count that needs attention, such as unread mentions. Hidden at zero; over 99 shows as 99+.
// `quiet` is for a count that informs without calling, such as unread messages.
Rectangle {
    property int count: 0
    property bool quiet: false

    visible: count > 0
    implicitWidth: Math.max(height, number.implicitWidth + Theme.space_2 * 2)
    implicitHeight: 18
    radius: height / 2
    color: quiet ? Theme.tile : Theme.danger

    Label {
        id: number

        anchors.centerIn: parent
        text: parent.count > 99 ? "99+" : parent.count
        size: "small"
        strong: true
        color: parent.quiet ? Theme.text : Theme.on_danger
    }
}
