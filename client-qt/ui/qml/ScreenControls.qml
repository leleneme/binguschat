// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat

// The buttons over a watched screen: its sound's volume (the speaker mutes it), a window of its own,
// the whole screen, and not watching it any more.
Rectangle {
    id: controls

    required property CallScene scene
    required property string member_id
    required property real volume
    required property bool sound_muted

    implicitWidth: row.implicitWidth + Theme.space_2
    implicitHeight: row.implicitHeight + Theme.space_1
    radius: Theme.radius_small
    color: Theme.scrim

    Row {
        id: row

        anchors.centerIn: parent
        spacing: 2

        IconButton {
            icon_name: controls.sound_muted || controls.volume < 0.005 ? "volume-x"
                : controls.volume < 0.34 ? "volume"
                : controls.volume < 0.84 ? "volume-1" : "volume-2"
            ink: Theme.on_scrim
            icon_size: 18
            implicitWidth: 32
            implicitHeight: 32
            tip: controls.sound_muted ? qsTr("Unmute") : qsTr("Mute")
            onActivated: controls.scene.toggle_screen_sound(controls.member_id)
        }

        Slider {
            anchors.verticalCenter: parent.verticalCenter
            ink: Theme.on_scrim
            from: 0
            to: 200
            value: controls.sound_muted ? 0 : Math.round(controls.volume * 100)
            onMoved: controls.scene.set_screen_volume(controls.member_id, value / 100)
        }

        Item {
            width: Theme.space_2
            height: 1
        }

        IconButton {
            icon_name: "external-link"
            ink: Theme.on_scrim
            icon_size: 18
            implicitWidth: 32
            implicitHeight: 32
            tip: qsTr("Pop Out")
            onActivated: controls.scene.pop_out(controls.member_id, false)
        }

        IconButton {
            icon_name: "maximize"
            ink: Theme.on_scrim
            icon_size: 18
            implicitWidth: 32
            implicitHeight: 32
            tip: qsTr("Full Screen")
            onActivated: controls.scene.pop_out(controls.member_id, true)
        }

        IconButton {
            icon_name: "eye-off"
            ink: Theme.on_scrim
            icon_size: 18
            implicitWidth: 32
            implicitHeight: 32
            tip: qsTr("Stop Watching")
            onActivated: controls.scene.stop_watching(controls.member_id)
        }
    }
}
