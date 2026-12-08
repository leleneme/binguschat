// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// The microphone and speakers, and how the voice is cleaned up before it is sent.
SettingsPage {
    id: page

    required property SettingsDialog settings

    function show_devices() {
        input_device.model = page.settings.input_devices
        input_device.currentIndex = page.settings.input_device_index
        output_device.model = page.settings.output_devices
        output_device.currentIndex = page.settings.output_device_index
    }

    title: qsTr("Voice & Audio")

    Component.onCompleted: show_devices()

    Connections {
        target: page.settings

        function onDevices_changed() {
            page.show_devices()
        }
    }

    SectionLabel {
        text: qsTr("Input Device")
    }

    ComboBox {
        id: input_device

        Layout.fillWidth: true
        enabled: page.settings.input_devices_ready
        onActivated: index => page.settings.choose_input_device(index)
    }

    SectionLabel {
        Layout.topMargin: Theme.space_3
        text: qsTr("Input Sensitivity")
    }

    Switch {
        text: qsTr("Automatically determine input sensitivity")
        checked: page.settings.automatic_sensitivity
        onToggled: page.settings.automatic_sensitivity = checked
    }

    LevelSlider {
        Layout.fillWidth: true
        from: -100
        to: 0
        value: page.settings.sensitivity_db
        level: page.settings.mic_level
        open: page.settings.mic_open
        automatic: page.settings.automatic_sensitivity
        value_text: qsTr("%1 dB").arg(Math.round(value))
        onMoved: page.settings.sensitivity_db = value
    }

    Hint {
        text: page.settings.automatic_sensitivity
            ? qsTr("Only your voice is sent, leaving out keyboards, clicks and other sounds.")
            : qsTr("Only sound above the line is sent: drag it just above the noise you want left out.")
    }

    SectionLabel {
        Layout.topMargin: Theme.space_3
        text: qsTr("Noise Suppression")
    }

    ColumnLayout {
        spacing: Theme.space_2

        Repeater {
            model: page.settings.noise_choices

            RadioButton {
                required property var modelData

                text: modelData.label
                checked: page.settings.noise_suppression === modelData.value
                onClicked: page.settings.noise_suppression = modelData.value
            }
        }
    }

    SectionLabel {
        Layout.topMargin: Theme.space_3
        text: qsTr("Microphone Test")
    }

    Hint {
        text: qsTr("Hear yourself as the others do, to compare these settings. Use headphones.")
    }

    Button {
        text: page.settings.microphone_listening ? qsTr("Stop Checking") : qsTr("Let's Check")
        available: page.settings.microphone_test_available
        tip: qsTr("Not available during a call.")
        onActivated: page.settings.toggle_microphone_test()
    }

    Label {
        Layout.fillWidth: true
        visible: text !== ""
        text: page.settings.microphone_test_status
        color: Theme.alert
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    SectionLabel {
        Layout.topMargin: Theme.space_3
        text: qsTr("Output Device")
    }

    ComboBox {
        id: output_device

        Layout.fillWidth: true
        enabled: page.settings.output_devices_ready
        onActivated: index => page.settings.choose_output_device(index)
    }
}
