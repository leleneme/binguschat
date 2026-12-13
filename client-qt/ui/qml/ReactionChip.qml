// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Window
import Binguschat
import Binguschat.Design

// Without an emoji, the button that adds one.
Rectangle {
    id: chip

    property string emoji
    property string count

    // A custom emoji: its name between colons, and its picture once it is on this device.
    property bool custom: false
    property string custom_name
    property string custom_picture
    property bool custom_animated: false
    property bool mine: false
    property bool hovered: false

    readonly property string picture: custom ? custom_picture : Emoji.source(emoji)

    implicitWidth: emoji === "" ? Theme.control_small + Theme.space_2 : content.implicitWidth + Theme.space_2 * 2
    implicitHeight: Theme.control_small
    radius: Theme.radius_small
    color: mine ? Theme.chosen : "transparent"
    border.width: Theme.border_width
    border.color: mine ? Theme.accent : hovered ? Theme.border_strong : Theme.border

    Tint {
        radius: chip.radius
        hovered: chip.hovered && !chip.mine
    }

    Row {
        id: content

        visible: chip.emoji !== ""
        anchors.centerIn: parent
        spacing: Theme.space_1

        Image {
            visible: chip.picture !== "" && !chip.custom_animated
            anchors.verticalCenter: parent.verticalCenter
            width: Theme.icon_small
            height: Theme.icon_small
            source: chip.custom_animated ? "" : chip.picture
            sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
            fillMode: Image.PreserveAspectFit
        }

        AnimatedEmoji {
            visible: chip.picture !== "" && chip.custom_animated
            anchors.verticalCenter: parent.verticalCenter
            width: Theme.icon_small
            height: Theme.icon_small
            source: chip.custom_animated ? chip.picture : ""
        }

        // A custom emoji not yet on this device keeps its room, so chips do not move when it arrives.
        Item {
            visible: chip.custom && chip.picture === "" && chip.custom_name === ""
            anchors.verticalCenter: parent.verticalCenter
            width: Theme.icon_small
            height: Theme.icon_small
        }

        Label {
            visible: chip.picture === "" && !(chip.custom && chip.custom_name === "")
            anchors.verticalCenter: parent.verticalCenter
            text: chip.custom ? chip.custom_name : chip.emoji
        }

        Label {
            anchors.verticalCenter: parent.verticalCenter
            size: "small"
            strong: true
            color: chip.mine ? Theme.accent : Theme.text_quiet
            text: chip.count
        }
    }

    Icon {
        visible: chip.emoji === ""
        anchors.centerIn: parent
        size: Theme.icon_small
        name: "smile"
        color: chip.hovered ? Theme.text : Theme.text_quiet
    }
}
