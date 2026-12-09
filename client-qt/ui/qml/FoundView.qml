// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import Binguschat
import Binguschat.Design

// Messages found away from their channel, as the message list shows them: a channel's pins, or the
// results of a search. A title over them, and a line in their place while there are none. Clicking a
// message shows it in its channel; Escape closes the panel.
Item {
    id: root

    required property MessageList list
    required property FoundPanel panel

    // The floating panel's border, inside which the rest goes.
    readonly property int inset: panel.floating ? Theme.border_width : 0

    Keys.onEscapePressed: root.panel.close_requested()

    FloatingSurface {
        anchors.fill: parent
        visible: root.panel.floating
    }

    Rectangle {
        anchors.fill: parent
        visible: !root.panel.floating
        color: Theme.surface

        Rectangle {
            width: Theme.border_width
            height: parent.height
            color: Theme.border
        }
    }

    Item {
        id: head

        x: root.inset + Theme.space_4
        y: root.inset
        width: root.width - 2 * root.inset - 2 * Theme.space_4
        height: Theme.control_large + Theme.space_2

        Icon {
            id: icon

            anchors.verticalCenter: parent.verticalCenter
            name: root.panel.icon
            size: Theme.icon_small
            color: Theme.text_quiet
        }

        Label {
            id: title

            anchors.left: icon.right
            anchors.leftMargin: Theme.space_2
            anchors.verticalCenter: parent.verticalCenter
            size: "heading"
            strong: true
            text: root.panel.title
        }

        Label {
            anchors.left: title.right
            anchors.leftMargin: Theme.space_2
            anchors.right: close.visible ? close.left : parent.right
            anchors.baseline: title.baseline
            size: "small"
            quiet: true
            text: root.panel.detail
        }

        IconButton {
            id: close

            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: !root.panel.floating
            size: "small"
            icon_name: "x"
            tip: qsTr("Close")
            onActivated: root.panel.close_requested()
        }
    }

    Divider {
        id: rule

        anchors.top: head.bottom
        x: root.inset
        width: root.width - 2 * root.inset
    }

    MessageStage {
        id: stage

        anchors.top: rule.bottom
        anchors.topMargin: Theme.space_1
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.inset + Theme.space_1
        x: root.inset
        width: root.width - 2 * root.inset
        list: root.list
        focus: true
    }

    Label {
        anchors.centerIn: stage
        width: stage.width - 2 * Theme.space_5
        visible: root.panel.status !== ""
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        quiet: true
        text: root.panel.status
    }
}
