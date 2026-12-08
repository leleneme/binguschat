// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// Where the account is signed in, to log out one device or all of them.
SettingsPage {
    id: page

    required property SettingsDialog settings

    signal sign_out_everywhere

    title: qsTr("Devices")

    Hint {
        text: qsTr("Where your account is signed in. Log out any device you do not recognize, then change your password.")
    }

    Table {
        Layout.fillWidth: true
        columns: [
            { title: qsTr("Device"), role: "name", weight: 2 },
            { title: qsTr("Signed In"), role: "created", weight: 2 },
            { title: qsTr("Last Active"), role: "active", weight: 2 },
            { title: qsTr("Expires"), role: "expires", weight: 2 }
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
            text: qsTr("Log Out Device")
            available: page.settings.can_end_session
            tip: page.settings.selected_session < 0 ? qsTr("Choose a device first.") : qsTr("Wait for the last change to finish.")
            onActivated: page.settings.end_session()
        }

        Button {
            text: qsTr("Refresh")
            variant: "quiet"
            onActivated: page.settings.refresh_sessions()
        }

        Item {
            Layout.fillWidth: true
        }

        Button {
            text: qsTr("Log Out Everywhere…")
            variant: "danger"
            onActivated: page.sign_out_everywhere()
        }
    }
}
