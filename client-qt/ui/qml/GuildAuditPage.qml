// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat
import Binguschat.Design

// What was done in the guild and by whom, newest first.
GuildTablePage {
    id: page

    required property GuildAudit audit

    title: qsTr("Audit Log")
    list: audit
    columns: [
        { title: qsTr("Date"), role: "date", weight: 3 },
        { title: qsTr("Member"), role: "member", weight: 3 },
        { title: qsTr("Action"), role: "action", weight: 4 },
        { title: qsTr("Target"), role: "target", weight: 3 }
    ]

    Button {
        text: qsTr("Load Older")
        available: page.audit.more && !page.audit.loading
        tip: available ? "" : page.audit.loading ? qsTr("Loading…") : qsTr("Everything is loaded.")
        onActivated: page.audit.load_older()
    }
}
