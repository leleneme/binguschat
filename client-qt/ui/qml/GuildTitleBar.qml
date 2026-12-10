// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// The guild's name over its channels, with a dot for its connection: green when connected, gray
// while connecting, red while disconnected. Its tip says why the guild is not up to date. A right
// click opens the guild's menu.
Rectangle {
    id: bar

    required property GuildTitle title

    implicitHeight: Theme.control_small
    color: Theme.surface_side

    Label {
        id: name

        anchors.left: parent.left
        anchors.leftMargin: Theme.space_3
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(implicitWidth, parent.width - anchors.leftMargin - Theme.space_3 - (dot.visible ? dot.width + Theme.space_2 : 0))
        textFormat: Text.StyledText
        text: Emoji.markup(bar.title.name !== "" ? bar.title.name : qsTr("No guild"), Theme.text_body)
        strong: true
    }

    Rectangle {
        id: dot

        anchors.left: name.right
        anchors.leftMargin: Theme.space_2
        anchors.verticalCenter: parent.verticalCenter
        width: Theme.space_2
        height: width
        radius: width / 2
        visible: bar.title.connection !== ""
        color: bar.title.connection === "connected" ? Theme.presence_online
            : bar.title.connection === "disconnected" ? Theme.presence_busy
            : Theme.presence_offline

        Accessible.name: bar.title.tip

        HoverHandler {
            id: dot_hover

            margin: Theme.space_1
        }

        ToolTip {
            text: bar.title.tip
            visible: dot_hover.hovered
            y: parent.height + Theme.space_2
            popupType: T.Popup.Window
        }
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: point => bar.title.request_menu(point.scenePosition)
    }
}
