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

    title: qsTrId("settings.system")

    SectionLabel {
        text: qsTrId("settings.screen_sharing")
    }

    Switch {
        objectName: "hardware_encoding"
        text: qsTrId("settings.enable_hardware_acceleration")
        enabled: page.settings.hardware_encoding_supported
        checked: page.settings.hardware_encoding_supported && page.settings.hardware_encoding
        onToggled: page.settings.hardware_encoding = checked
    }

    Hint {
        text: page.settings.hardware_encoding_supported
            ? qsTrId("settings.uses_gpu_for_encoding")
            : qsTrId("settings.not_available_right_now")
    }
}
