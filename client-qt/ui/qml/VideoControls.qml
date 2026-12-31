// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

Rectangle {
    id: controls

    required property VideoPlayer player
    property bool can_save: false

    readonly property bool narrow: width < 320

    // Which of targets() the keyboard is on, or -1.
    property int current: -1

    signal save_requested

    // What the keyboard reaches, in order. Playing and pausing is left to the video itself.
    function targets() {
        const found = [seeker, sound];

        if (!narrow)
            found.push(volume);

        if (can_save)
            found.push(save);

        found.push(screen);
        return found;
    }

    function label(target) {
        return target === seeker ? qsTrId("video.seek") : target === volume ? volume.label : (target as Control).tip;
    }

    function activate(target) {
        if (target !== seeker && target !== volume)
            (target as Control).activated();
    }

    function skip(direction) {
        player.seek(player.position + direction * 5000);
    }

    function change_volume(direction) {
        player.volume += direction * 0.1;
    }

    // Whether the target takes the left and right keys.
    function adjust(target, direction) {
        if (target === seeker)
            skip(direction);
        else if (target === volume)
            change_volume(direction);
        else
            return false;

        return true;
    }

    implicitHeight: Theme.control_medium
    color: Theme.scrim

    component Control: IconButton {
        variant: "overlay"
        size: "small"
        focusPolicy: Qt.NoFocus
    }

    Item {
        parent: controls.targets()[controls.current] ?? controls
        anchors.fill: parent
        visible: controls.current >= 0

        FocusRing {
            control_radius: Theme.control_small / 2
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.space_1
        anchors.rightMargin: Theme.space_1
        spacing: 2

        Control {
            icon_name: controls.player.playing ? "pause" : "play"
            tip: controls.player.playing ? qsTrId("video.pause") : qsTrId("video.play")
            onActivated: controls.player.toggle()
        }

        Label {
            visible: !controls.narrow
            size: "small"
            color: Theme.on_scrim
            text: qsTrId("video.position").arg(controls.player.time_text(controls.player.position)).arg(controls.player.time_text(controls.player.duration))
        }

        // Goes there once let go: each place asks for another part of the file.
        Slider {
            id: seeker

            Layout.fillWidth: true
            Layout.leftMargin: Theme.space_1
            Layout.rightMargin: Theme.space_1
            focusPolicy: Qt.NoFocus
            ink: Theme.on_scrim
            enabled: controls.player.duration > 0
            from: 0
            to: Math.max(1, controls.player.duration)

            onPressedChanged: {
                if (!pressed)
                    controls.player.seek(Math.round(value));
            }

            Binding {
                target: seeker
                property: "value"
                value: controls.player.position
                when: !seeker.pressed
                restoreMode: Binding.RestoreNone
            }

            ToolTip {
                visible: seeker.pressed
                text: controls.player.time_text(seeker.value)
            }
        }

        Control {
            id: sound

            icon_name: controls.player.muted || controls.player.volume < 0.005 ? "volume-x"
                : controls.player.volume < 0.34 ? "volume"
                : controls.player.volume < 0.67 ? "volume-1" : "volume-2"
            tip: controls.player.muted ? qsTrId("video.unmute") : qsTrId("video.mute")
            onActivated: controls.player.muted = !controls.player.muted
        }

        Slider {
            id: volume

            readonly property string label: qsTrId("video.volume").arg(Math.round(value * 100))

            Layout.preferredWidth: 64
            visible: !controls.narrow
            focusPolicy: Qt.NoFocus
            ink: Theme.on_scrim
            from: 0
            to: 1
            value: controls.player.muted ? 0 : controls.player.volume
            onMoved: controls.player.volume = value

            ToolTip {
                visible: volume.pressed
                text: volume.label
            }
        }

        Control {
            id: save

            visible: controls.can_save
            icon_name: "download"
            tip: qsTrId("video.download")
            onActivated: controls.save_requested()
        }

        Control {
            id: screen

            icon_name: controls.player.full_screen ? "minimize" : "maximize"
            tip: controls.player.full_screen ? qsTrId("video.exit_full_screen") : qsTrId("video.full_screen")
            onActivated: controls.player.full_screen = !controls.player.full_screen
        }
    }
}
