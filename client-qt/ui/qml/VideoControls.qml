// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat
import Binguschat.Design

// The time over the buttons, so both fit a video in a narrow window. The volume slider goes first
// when they do not; the button beside it still mutes.
Rectangle {
    id: controls

    required property VideoPlayer player

    // In milliseconds.
    readonly property int key_step: 5000

    // What the buttons leave for the time and the volume.
    readonly property real room: width - Theme.space_2 - play_button.width - sound_button.width - save_button.width - screen_button.width

    implicitHeight: time_slider.height + play_button.height + Theme.space_1
    radius: Theme.radius_small
    color: Theme.scrim

    Slider {
        id: time_slider

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: Theme.space_2
        anchors.rightMargin: Theme.space_2
        ink: Theme.on_scrim
        from: 0
        to: Math.max(1, controls.player.duration)
        enabled: controls.player.duration > 0
        onMoved: controls.player.seek(value)

        // Not a step size: dragging would snap to it too.
        Keys.onLeftPressed: controls.player.seek(controls.player.position - controls.key_step)
        Keys.onRightPressed: controls.player.seek(controls.player.position + controls.key_step)

        Accessible.name: qsTr("Time")

        // While it is dragged, the slider leads and the video follows.
        Binding {
            target: time_slider
            property: "value"
            value: controls.player.position
            when: !time_slider.pressed
            restoreMode: Binding.RestoreNone
        }
    }

    Row {
        anchors.left: parent.left
        anchors.leftMargin: Theme.space_1
        anchors.top: time_slider.bottom
        spacing: Theme.space_1

        IconButton {
            id: play_button

            icon_name: controls.player.playing ? "pause" : "play"
            variant: "overlay"
            size: "small"
            tip: controls.player.playing ? qsTr("Pause") : qsTr("Play")
            onActivated: controls.player.toggle()
        }

        Label {
            id: time_label

            anchors.verticalCenter: parent.verticalCenter
            visible: controls.room >= implicitWidth + 2 * Theme.space_1
            size: "small"
            color: Theme.on_scrim
            text: controls.player.time
        }
    }

    Row {
        anchors.right: parent.right
        anchors.rightMargin: Theme.space_1
        anchors.top: time_slider.bottom

        IconButton {
            id: sound_button

            icon_name: controls.player.sound_muted || controls.player.volume < 0.005 ? "volume-x"
                : controls.player.volume < 0.34 ? "volume"
                : controls.player.volume < 0.67 ? "volume-1" : "volume-2"
            variant: "overlay"
            size: "small"
            tip: controls.player.sound_muted ? qsTr("Unmute") : qsTr("Mute")
            onActivated: controls.player.toggle_sound()
        }

        Slider {
            id: volume_slider

            anchors.verticalCenter: parent.verticalCenter
            visible: controls.room >= time_label.implicitWidth + implicitWidth + 3 * Theme.space_1
            ink: Theme.on_scrim
            from: 0
            to: 100
            stepSize: 1
            value: controls.player.sound_muted ? 0 : Math.round(controls.player.volume * 100)
            onMoved: controls.player.set_volume(value / 100)

            Accessible.name: qsTr("Volume")

            ToolTip {
                visible: volume_slider.hovered || volume_slider.pressed
                text: qsTr("Volume: %1%").arg(Math.round(volume_slider.value))
            }
        }

        IconButton {
            id: save_button

            icon_name: "download"
            variant: "overlay"
            size: "small"
            tip: qsTr("Download")
            available: controls.player.can_save
            onActivated: controls.player.save()
        }

        IconButton {
            id: screen_button

            icon_name: controls.player.full_screen ? "minimize" : "maximize"
            variant: "overlay"
            size: "small"
            tip: controls.player.full_screen ? qsTr("Exit Full Screen") : qsTr("Full Screen")
            onActivated: controls.player.toggle_full_screen()
        }
    }
}
