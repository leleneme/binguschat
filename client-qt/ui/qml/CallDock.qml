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
            text: qsTrId("call.join_voice")
            onActivated: dock.scene.join()
        }

        IconButton {
            visible: dock.scene.joined
            icon_name: dock.scene.muted ? "mic-off" : "mic"
            variant: dock.scene.muted ? "alert" : "plain"
            size: "large"
            tip: dock.scene.muted ? qsTrId("call.unmute") : qsTrId("call.mute")
            onActivated: dock.scene.toggle_muted()
        }

        IconButton {
            visible: dock.scene.joined
            icon_name: dock.scene.camera_on ? "video" : "video-off"
            size: "large"
            selected: dock.scene.camera_on
            available: dock.scene.camera_allowed || dock.scene.camera_on
            tip: !available ? qsTrId("call.you_cannot_use_video")
                : dock.scene.camera_on ? qsTrId("call.turn_off_camera") : qsTrId("call.turn_on_camera")
            onActivated: dock.scene.toggle_camera()
        }

        IconButton {
            visible: dock.scene.joined
            icon_name: "monitor"
            size: "large"
            selected: dock.scene.sharing
            available: dock.scene.share_allowed || dock.scene.sharing
            tip: !available ? qsTrId("call.you_cannot_share_screen")
                : dock.scene.sharing ? qsTrId("call.stop_sharing") : qsTrId("call.share_screen")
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
            tip: qsTrId("call.disconnect")
            onActivated: dock.scene.leave()
        }
    }
}
