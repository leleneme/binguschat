// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Binguschat.Design

// A list in a frame to choose one entry from, with its title and the buttons that act on it above.
Rectangle {
    id: panel

    property string title
    property alias model: list.model
    property alias delegate: list.delegate
    property alias header: list.header
    default property alias tools: tools.data

    implicitWidth: Theme.control_large * 6
    radius: Theme.radius_large
    color: Theme.surface_side
    border.width: Theme.border_width
    border.color: Theme.border

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space_2
        spacing: Theme.space_1

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space_2
            spacing: 0

            SectionLabel {
                Layout.fillWidth: true
                text: panel.title
                visible: text !== ""
            }

            Row {
                id: tools

                Layout.alignment: Qt.AlignRight
            }
        }

        ListView {
            id: list

            // Nothing is drawn as a highlight; without this its empty item glides after the current row.
            highlightFollowsCurrentItem: false

            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: Theme.space_1
            boundsBehavior: Flickable.StopAtBounds

            T.ScrollBar.vertical: ScrollBar { }
        }
    }
}
