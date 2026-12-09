// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat
import Binguschat.Design

// Who is banned and why, to lift bans.
GuildTablePage {
    id: page

    required property GuildBans bans

    readonly property string chosen_name: bans.current >= 0 && bans.current < bans.rows.length ? bans.rows[bans.current].member : ""

    title: qsTr("Bans")
    list: bans
    columns: [
        { title: qsTr("Member"), role: "member", weight: 3 },
        { title: qsTr("Reason"), role: "reason", weight: 4 },
        { title: qsTr("Banned By"), role: "by", weight: 3 },
        { title: qsTr("Date"), role: "date", weight: 3 }
    ]

    Button {
        text: qsTr("Lift Ban")
        available: page.bans.current >= 0
        tip: available ? "" : qsTr("Choose a ban first.")
        onActivated: unban_dialog.open()
    }

    ConfirmDialog {
        id: unban_dialog

        title: qsTr("Lift Ban")
        message: qsTr("Lift the ban on %1? They can join again as the guild's membership mode allows.").arg(page.chosen_name)
        confirm_text: qsTr("Lift Ban")
        destructive: false
        onConfirmed: page.bans.unban()
    }
}
