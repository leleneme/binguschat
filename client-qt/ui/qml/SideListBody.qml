// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import Binguschat
import Binguschat.Design

// The scrolling part of a side list: the rows, a heading above them and a note below. Keeps its
// place when the rows are filled again, unless told to go back to the top.
ListView {
    id: view

    // Nothing is drawn as a highlight; without this its empty item glides after the current row.
    highlightFollowsCurrentItem: false

    required property SideList list

    property real kept_place: 0
    property real wanted_place: 0

    function go_to_place() {
        contentY = Math.max(originY - topMargin, Math.min(wanted_place, originY + contentHeight + bottomMargin - height))
    }

    clip: true
    focus: true
    boundsBehavior: Flickable.StopAtBounds
    keyNavigationEnabled: false
    leftMargin: Theme.space_2
    rightMargin: Theme.space_2
    topMargin: Theme.space_2
    bottomMargin: Theme.space_2
    model: list.rows

    ScrollBar.vertical: ScrollBar { }

    header: Item {
        width: ListView.view.width - ListView.view.leftMargin - ListView.view.rightMargin
        height: view.list.heading !== "" ? Theme.row_height - Theme.space_2 : 0
        visible: view.list.heading !== ""

        SectionLabel {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: Theme.space_2
            anchors.bottomMargin: Theme.space_1
            text: view.list.heading
        }
    }

    footer: Item {
        width: ListView.view.width - ListView.view.leftMargin - ListView.view.rightMargin
        height: view.list.note !== "" ? note.implicitHeight + Theme.space_3 : 0
        visible: view.list.note !== ""

        Label {
            id: note

            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: Theme.space_2
            text: view.list.note
            size: "small"
            quiet: true
            wrapMode: Text.Wrap
        }
    }

    Connections {
        target: view.list

        function onRefill_started() {
            view.kept_place = view.contentY
        }

        function onRefill_done(keep_place: bool) {
            view.wanted_place = keep_place ? view.kept_place : view.originY - view.topMargin
            Qt.callLater(view.go_to_place)
        }
    }
}
