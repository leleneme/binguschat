// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Binguschat.Design

// A page of the settings: its title over what it holds, scrolling when it does not fit.
Item {
    id: page

    property string title
    default property alias content: column.data

    Flickable {
        id: flick

        anchors.fill: parent
        contentWidth: width
        contentHeight: column.implicitHeight + Theme.space_5 + Theme.space_6
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        T.ScrollBar.vertical: ScrollBar { }

        ColumnLayout {
            id: column

            x: Theme.space_6
            y: Theme.space_5
            width: Math.min(flick.width - Theme.space_6 * 2, Theme.control_large * 16)
            spacing: Theme.space_4

            Label {
                text: page.title
                size: "heading"
                strong: true
            }
        }
    }
}
