// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Window

// A person's picture, from an image://avatar URL, with their presence at the corner if given:
// online, idle, busy or offline. The ring around the dot is the color behind the avatar.
Item {
    id: avatar

    property string source
    property int size: 32
    property string presence
    property color ring: Theme.surface

    implicitWidth: size
    implicitHeight: size

    Image {
        anchors.fill: parent
        source: avatar.source
        sourceSize: Qt.size(avatar.size * Screen.devicePixelRatio, avatar.size * Screen.devicePixelRatio)
        smooth: true
    }

    Rectangle {
        readonly property real side: Math.max(10, Math.round(avatar.size * 0.32))

        visible: avatar.presence !== ""
        x: avatar.size - side + 2
        y: avatar.size - side + 2
        width: side
        height: side
        radius: side / 2
        color: avatar.presence === "online" ? Theme.presence_online
            : avatar.presence === "idle" ? Theme.presence_idle
            : avatar.presence === "busy" ? Theme.presence_busy
            : Theme.presence_offline
        border.width: 2
        border.color: avatar.ring
    }
}
