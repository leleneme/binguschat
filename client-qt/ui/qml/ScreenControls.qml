// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat.Design

// The buttons over a watched screen: its sound's volume (the speaker mutes it), and, where they make
// sense, a window of its own, the whole screen, and not watching it any more.
Rectangle {
    id: controls

    required property real volume
    required property bool sound_muted

    property bool can_pop_out: true
    property bool can_stop: true
    property bool full_screen: false

    signal sound_toggled
    signal volume_moved(real volume)
    signal pop_out_requested
    signal full_screen_requested
    signal stop_requested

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
            variant: "overlay"
            size: "small"
            tip: controls.sound_muted ? qsTr("Unmute") : qsTr("Mute")
            onActivated: controls.sound_toggled()
        }

        Slider {
            id: volume_slider

            anchors.verticalCenter: parent.verticalCenter
            ink: Theme.on_scrim
            from: 0
            to: 200
            value: controls.sound_muted ? 0 : Math.round(controls.volume * 100)
            onMoved: controls.volume_moved(value / 100)

            ToolTip {
                visible: volume_slider.hovered || volume_slider.pressed
                text: qsTr("Volume: %1%").arg(Math.round(volume_slider.value))
            }
        }

        Item {
            width: Theme.space_2
            height: 1
        }

        IconButton {
            visible: controls.can_pop_out
            icon_name: "external-link"
            variant: "overlay"
            size: "small"
            tip: qsTr("Pop Out")
            onActivated: controls.pop_out_requested()
        }

        IconButton {
            icon_name: controls.full_screen ? "minimize" : "maximize"
            variant: "overlay"
            size: "small"
            tip: controls.full_screen ? qsTr("Exit Full Screen") : qsTr("Full Screen")
            onActivated: controls.full_screen_requested()
        }

        IconButton {
            visible: controls.can_stop
            icon_name: "eye-off"
            variant: "overlay"
            size: "small"
            tip: qsTr("Stop Watching")
            onActivated: controls.stop_requested()
        }
    }
}
