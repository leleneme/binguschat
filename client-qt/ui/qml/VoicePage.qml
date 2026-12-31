// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

SettingsPage {
    id: page

    required property SettingsDialog settings

    function show_devices() {
        input_device.model = page.settings.input_devices
        input_device.currentIndex = page.settings.input_device_index
        output_device.model = page.settings.output_devices
        output_device.currentIndex = page.settings.output_device_index
    }

    title: qsTrId("voice.voice_audio")

    Component.onCompleted: show_devices()

    Connections {
        target: page.settings

        function onDevices_changed() {
            page.show_devices()
        }
    }

    SectionLabel {
        text: qsTrId("voice.input_device")
    }

    ComboBox {
        id: input_device

        Layout.fillWidth: true
        enabled: page.settings.input_devices_ready
        onActivated: index => page.settings.choose_input_device(index)
    }

    SectionLabel {
        Layout.topMargin: Theme.space_3
        text: qsTrId("voice.input_sensitivity")
    }

    Switch {
        text: qsTrId("voice.automatically_determine_input_sensitivity")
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
        value_text: qsTrId("voice.db").arg(Math.round(value))
        onMoved: page.settings.sensitivity_db = value
    }

    Hint {
        text: page.settings.automatic_sensitivity
            ? qsTrId("voice.only_voice_sent_leaving")
            : qsTrId("voice.only_sound_above_line")
    }

    SectionLabel {
        Layout.topMargin: Theme.space_3
        text: qsTrId("voice.noise_suppression")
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
        text: qsTrId("voice.microphone_test")
    }

    Hint {
        text: qsTrId("voice.hear_yourself_others_do")
    }

    Button {
        text: page.settings.microphone_listening ? qsTrId("voice.stop_checking") : qsTrId("voice.let_check")
        available: page.settings.microphone_test_available
        tip: qsTrId("voice.not_available_during_call")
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
        text: qsTrId("voice.output_device")
    }

    ComboBox {
        id: output_device

        Layout.fillWidth: true
        enabled: page.settings.output_devices_ready
        onActivated: index => page.settings.choose_output_device(index)
    }
}
