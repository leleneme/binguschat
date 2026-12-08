// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick

// A line about the view's state: `info`, or `alert` when something went wrong. An action that fixes
// it sits on the same line.
Rectangle {
    id: banner

    property string kind: "info"
    property string text
    property string action_text

    signal action_activated

    readonly property color ink: kind === "alert" ? Theme.alert : Theme.accent

    implicitWidth: 360
    implicitHeight: Math.max(Theme.control_medium, message.implicitHeight + Theme.space_2 * 2)
    radius: Theme.radius_small
    color: Qt.alpha(ink, 0.12)

    Icon {
        id: icon

        x: Theme.space_3
        anchors.verticalCenter: parent.verticalCenter
        name: banner.kind === "alert" ? "alert-circle" : "info"
        size: Theme.icon_small
        color: banner.ink
    }

    Label {
        id: message

        anchors.verticalCenter: parent.verticalCenter
        x: icon.x + icon.width + Theme.space_2
        width: (action.visible ? action.x - Theme.space_2 : parent.width - Theme.space_3) - x
        text: banner.text
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    Button {
        id: action

        anchors.right: parent.right
        anchors.rightMargin: Theme.space_1
        anchors.verticalCenter: parent.verticalCenter
        visible: banner.action_text !== ""
        variant: "quiet"
        size: "small"
        text: banner.action_text
        onActivated: banner.action_activated()
    }
}
