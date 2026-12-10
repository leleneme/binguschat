// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat
import Binguschat.Design

// A guild's icon: its initials (or emoji) on its color, in a rounded square.
Rectangle {
    id: icon

    property string initials
    property color fill
    property int size: Theme.control_large

    implicitWidth: size
    implicitHeight: size
    radius: size / 4

    gradient: Gradient {
        GradientStop { position: 0; color: Qt.lighter(icon.fill, 1.1) }
        GradientStop { position: 1; color: Qt.darker(icon.fill, 1.08) }
    }

    Label {
        anchors.centerIn: parent
        textFormat: Text.StyledText
        text: Emoji.markup(icon.initials, Math.round(icon.size * 2 / 5))
        font.pixelSize: Math.round(icon.size * 2 / 5)
        strong: true
        color: Theme.on_accent
    }
}
