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

    title: qsTr("System")

    SectionLabel {
        text: qsTr("Screen Sharing")
    }

    Switch {
        objectName: "hardware_encoding"
        text: qsTr("Use the graphics card to encode your screen")
        enabled: page.settings.hardware_encoding_supported
        checked: page.settings.hardware_encoding_supported && page.settings.hardware_encoding
        onToggled: page.settings.hardware_encoding = checked
    }

    Hint {
        text: page.settings.hardware_encoding_supported
            ? qsTr("Uses less of your processor. If your graphics card can't do it, the processor is used. Turn this off if others see problems in the screen you share.")
            : qsTr("Not available in this version of the app. Your processor is used.")
    }
}
