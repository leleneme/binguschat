// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat
import Binguschat.Design

GuildTablePage {
    id: page

    required property GuildAudit audit

    title: qsTrId("guild_audit.audit_log")
    list: audit
    columns: [
        { title: qsTrId("guild_audit.date"), role: "date", weight: 3 },
        { title: qsTrId("guild_audit.member"), role: "member", weight: 3 },
        { title: qsTrId("guild_audit.action"), role: "action", weight: 4 },
        { title: qsTrId("guild_audit.target"), role: "target", weight: 3 }
    ]

    Button {
        text: qsTrId("guild_audit.load_older")
        available: page.audit.more && !page.audit.loading
        tip: available ? "" : page.audit.loading ? qsTrId("guild_audit.loading") : qsTrId("guild_audit.everything_loaded")
        onActivated: page.audit.load_older()
    }
}
