// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat
import Binguschat.Design

Rectangle {
    id: dock

    required property CallScene scene

    implicitWidth: row.implicitWidth + Theme.space_2 * 2
    implicitHeight: Theme.control_large + Theme.space_2 * 2
    radius: height / 2
    color: dock.scene.joined ? Theme.surface_raised : "transparent"
    border.color: dock.scene.joined ? Theme.border : "transparent"

    Row {
        id: row

        anchors.centerIn: parent
        spacing: Theme.space_1

        Button {
            visible: dock.scene.can_join
            variant: "primary"
            size: "large"
            text: qsTr("Join Voice")
            onActivated: dock.scene.join()
        }

        IconButton {
            visible: dock.scene.joined
            icon_name: dock.scene.muted ? "mic-off" : "mic"
            variant: dock.scene.muted ? "alert" : "plain"
            size: "large"
            tip: dock.scene.muted ? qsTr("Unmute") : qsTr("Mute")
            onActivated: dock.scene.toggle_muted()
        }

        IconButton {
            visible: dock.scene.joined
            icon_name: dock.scene.camera_on ? "video" : "video-off"
            size: "large"
            selected: dock.scene.camera_on
            available: dock.scene.camera_allowed || dock.scene.camera_on
            tip: !available ? qsTr("You cannot use video in this channel")
                : dock.scene.camera_on ? qsTr("Turn Off Camera") : qsTr("Turn On Camera")
            onActivated: dock.scene.toggle_camera()
        }

        IconButton {
            visible: dock.scene.joined
            icon_name: "monitor"
            size: "large"
            selected: dock.scene.sharing
            available: dock.scene.share_allowed || dock.scene.sharing
            tip: !available ? qsTr("You cannot share your screen in this channel")
                : dock.scene.sharing ? qsTr("Stop Sharing") : qsTr("Share Your Screen")
            onActivated: {
                const corner = mapToItem(null, 0, 0)
                dock.scene.share_screen(Qt.point(corner.x, corner.y))
            }
        }

        Item {
            visible: dock.scene.joined
            width: Theme.space_2
            height: 1
        }

        IconButton {
            visible: dock.scene.joined
            implicitWidth: Theme.control_large + Theme.space_4
            icon_name: "phone-off"
            variant: "danger"
            size: "large"
            tip: qsTr("Disconnect")
            onActivated: dock.scene.leave()
        }
    }
}
