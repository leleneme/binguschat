// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Layouts
import Binguschat.Design

// A section of the guild settings: its title over what it holds, which fills the rest.
Item {
    id: page

    property string title
    default property alias content: column.data

    ColumnLayout {
        id: column

        anchors.fill: parent
        anchors.leftMargin: Theme.space_6
        anchors.rightMargin: Theme.space_6
        anchors.topMargin: Theme.space_5
        anchors.bottomMargin: Theme.space_5
        spacing: Theme.space_4

        Label {
            text: page.title
            size: "heading"
            strong: true
        }
    }
}
