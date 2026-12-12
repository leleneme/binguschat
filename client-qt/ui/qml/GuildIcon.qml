// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Window
import Binguschat
import Binguschat.Design

Rectangle {
    id: icon

    property string initials

    // An image://avatar URL; the initials stand in until there is one.
    property string picture
    property color fill
    property int size: Theme.control_large

    implicitWidth: size
    implicitHeight: size
    radius: size / 4
    color: "transparent"
    gradient: icon.picture === "" ? initials_fill : null

    Gradient {
        id: initials_fill

        GradientStop { position: 0; color: Qt.lighter(icon.fill, 1.1) }
        GradientStop { position: 1; color: Qt.darker(icon.fill, 1.08) }
    }

    Image {
        anchors.fill: parent
        visible: icon.picture !== ""
        source: icon.picture
        sourceSize: Qt.size(icon.size * Screen.devicePixelRatio, icon.size * Screen.devicePixelRatio)
        smooth: true
    }

    Label {
        visible: icon.picture === ""
        anchors.centerIn: parent
        textFormat: Text.StyledText
        text: Emoji.markup(icon.initials, Math.round(icon.size * 2 / 5))
        font.pixelSize: Math.round(icon.size * 2 / 5)
        strong: true
        color: Theme.on_accent
    }
}
