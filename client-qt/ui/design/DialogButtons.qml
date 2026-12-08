// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick

// The row of buttons at the bottom of a Dialog, to the right. Put the main one last.
Item {
    default property alias buttons: row.data

    implicitWidth: row.implicitWidth + Theme.space_5 * 2
    implicitHeight: row.implicitHeight + Theme.space_5

    Row {
        id: row

        anchors.right: parent.right
        anchors.rightMargin: Theme.space_5
        anchors.top: parent.top
        spacing: Theme.space_2
    }
}
