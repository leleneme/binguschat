// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat
import Binguschat.Design

// In place of a tab's messages: why there are none, such as "Choose a channel." or a failure, and
// the button that fixes it when there is one.
Rectangle {
    id: page

    required property TabNotice notice

    color: Theme.surface

    Column {
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.space_5, Theme.dialog_width)
        spacing: Theme.space_3

        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            elide: Text.ElideNone
            quiet: true
            text: page.notice.text
        }

        Button {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: page.notice.action_text !== ""
            text: page.notice.action_text
            onActivated: page.notice.act()
        }
    }
}
