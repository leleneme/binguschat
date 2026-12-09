// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// A section of the guild settings that is a table loaded from the guild, with what the last request
// said and the buttons that act on the chosen row.
GuildPage {
    id: page

    required property GuildList list
    property alias columns: table.columns
    default property alias actions: buttons.data

    Table {
        id: table

        Layout.fillWidth: true
        Layout.fillHeight: true
        rows: page.list.rows
        current_index: page.list.current
        onSelected: index => page.list.select(index)
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space_2

        Label {
            Layout.fillWidth: true
            text: page.list.status
            color: page.list.failed ? Theme.alert : Theme.text_quiet
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        Button {
            text: qsTr("Refresh")
            variant: "quiet"
            available: !page.list.loading
            tip: available ? "" : qsTr("Loading…")
            onActivated: page.list.refresh()
        }

        RowLayout {
            id: buttons

            spacing: Theme.space_2
        }
    }
}
