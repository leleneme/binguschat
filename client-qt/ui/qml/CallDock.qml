// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat

// The call's buttons, in a bar below the tiles. Before joining, only Join.
Rectangle {
    id: dock

    required property CallScene scene

    implicitWidth: row.implicitWidth + Theme.space_2 * 2
    implicitHeight: Theme.control_height + Theme.space_2 * 2
    radius: height / 2
    color: dock.scene.joined ? Theme.raised : "transparent"
    border.color: dock.scene.joined ? Theme.line : "transparent"

    Row {
        id: row

        anchors.centerIn: parent
        spacing: Theme.space_1

        Button {
            visible: dock.scene.can_join
            text: qsTr("Join Voice")
            onClicked: dock.scene.join()
        }

        IconButton {
            visible: dock.scene.joined
            icon_name: dock.scene.muted ? "mic-off" : "mic"
            ink: dock.scene.muted ? Theme.warning : Theme.text
            fill: dock.scene.muted ? Qt.alpha(Theme.warning, 0.14) : "transparent"
            tip: dock.scene.muted ? qsTr("Unmute") : qsTr("Mute")
            onActivated: dock.scene.toggle_muted()
        }

        IconButton {
            visible: dock.scene.joined
            icon_name: dock.scene.camera_on ? "video" : "video-off"
            fill: dock.scene.camera_on ? Qt.alpha(Theme.text, 0.1) : "transparent"
            available: dock.scene.camera_allowed || dock.scene.camera_on
            tip: !available ? qsTr("You cannot use video in this channel")
                : dock.scene.camera_on ? qsTr("Turn Off Camera") : qsTr("Turn On Camera")
            onActivated: dock.scene.toggle_camera()
        }

        IconButton {
            visible: dock.scene.joined
            icon_name: "monitor"
            fill: dock.scene.sharing ? Qt.alpha(Theme.text, 0.1) : "transparent"
            available: dock.scene.share_allowed || dock.scene.sharing
            tip: !available ? qsTr("You cannot share your screen in this channel")
                : dock.scene.sharing ? qsTr("Stop Sharing") : qsTr("Share Your Screen")
            onActivated: dock.scene.share_screen()
        }

        Item {
            visible: dock.scene.joined
            width: Theme.space_2
            height: 1
        }

        IconButton {
            visible: dock.scene.joined
            implicitWidth: 56
            icon_name: "phone-off"
            ink: "white"
            fill: Theme.danger
            tip: qsTr("Disconnect")
            onActivated: dock.scene.leave()
        }
    }
}
