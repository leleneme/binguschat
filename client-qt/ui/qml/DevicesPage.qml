// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

SettingsPage {
    id: page

    required property SettingsDialog settings

    signal sign_out_everywhere

    title: qsTrId("devices.devices")

    Hint {
        text: qsTrId("devices.where_account_signed_in")
    }

    Table {
        Layout.fillWidth: true
        columns: [
            { title: qsTrId("devices.device"), role: "name", weight: 2 },
            { title: qsTrId("devices.signed_in"), role: "created", weight: 2 },
            { title: qsTrId("devices.last_active"), role: "active", weight: 2 },
            { title: qsTrId("devices.expires"), role: "expires", weight: 2 }
        ]
        rows: page.settings.sessions
        strong_role: "current"
        current_index: page.settings.selected_session
        onSelected: index => page.settings.select_session(index)
    }

    Banner {
        Layout.fillWidth: true
        visible: page.settings.sessions_status !== ""
        kind: "alert"
        text: page.settings.sessions_status
    }

    RowLayout {
        spacing: Theme.space_2

        Button {
            text: qsTrId("devices.log_out_device")
            available: page.settings.can_end_session
            tip: page.settings.selected_session < 0 ? qsTrId("devices.choose_device_first") : qsTrId("devices.wait_for_last_change")
            onActivated: page.settings.end_session()
        }

        Button {
            text: qsTrId("devices.refresh")
            variant: "quiet"
            onActivated: page.settings.refresh_sessions()
        }

        Item {
            Layout.fillWidth: true
        }

        Button {
            text: qsTrId("devices.log_out_everywhere")
            variant: "danger"
            onActivated: page.sign_out_everywhere()
        }
    }
}
