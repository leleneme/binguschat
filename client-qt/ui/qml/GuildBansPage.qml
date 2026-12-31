// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat
import Binguschat.Design

GuildTablePage {
    id: page

    required property GuildBans bans

    readonly property string chosen_name: bans.current >= 0 && bans.current < bans.rows.length ? bans.rows[bans.current].member : ""

    title: qsTrId("guild_bans.bans")
    list: bans
    columns: [
        { title: qsTrId("guild_bans.member"), role: "member", weight: 3 },
        { title: qsTrId("guild_bans.reason"), role: "reason", weight: 4 },
        { title: qsTrId("guild_bans.banned_by"), role: "by", weight: 3 },
        { title: qsTrId("guild_bans.date"), role: "date", weight: 3 }
    ]

    Button {
        text: qsTrId("guild_bans.lift_ban")
        available: page.bans.current >= 0
        tip: available ? "" : qsTrId("guild_bans.choose_ban_first")
        onActivated: unban_dialog.open()
    }

    ConfirmDialog {
        id: unban_dialog

        title: qsTrId("guild_bans.lift_ban")
        message: qsTrId("guild_bans.lift_ban_on_can").arg(page.chosen_name)
        confirm_text: qsTrId("guild_bans.lift_ban")
        destructive: false
        onConfirmed: page.bans.unban()
    }
}
