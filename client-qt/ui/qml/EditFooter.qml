// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// Reset and Save Changes under an editor, with what came of the last change.
RowLayout {
    id: footer

    required property GuildSection section
    property bool dirty

    readonly property bool can_save: dirty && !section.busy
    readonly property string reason: section.busy ? qsTr("Wait for the last change to finish.") : qsTr("Nothing has changed.")

    signal reset
    signal save

    spacing: Theme.space_2

    Label {
        Layout.fillWidth: true
        text: footer.section.status
        color: footer.section.failed ? Theme.alert : Theme.text_quiet
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    Button {
        text: qsTr("Reset")
        available: footer.can_save
        tip: available ? "" : footer.reason
        onActivated: footer.reset()
    }

    Button {
        text: qsTr("Save Changes")
        variant: "primary"
        available: footer.can_save
        tip: available ? "" : footer.reason
        onActivated: footer.save()
    }
}
