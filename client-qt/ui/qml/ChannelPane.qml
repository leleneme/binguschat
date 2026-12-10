// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import Binguschat
import Binguschat.Design

// One tab: the channel's messages with the composer under them, a notice instead of them, or a voice
// channel's call. The composer's suggestions show over the messages. Files dropped anywhere on the
// tab go with the next message.
Rectangle {
    id: pane

    required property ChannelTab tab

    color: Theme.surface

    onVisibleChanged: if (!visible) tab.box.hide_completions()

    // Messages stop at the tabs above and at the composer below.
    Item {
        id: stage

        clip: true
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: compose.visible ? compose.top : parent.bottom

        ChannelNotice {
            anchors.fill: parent
            visible: pane.tab.page === "notice"
            notice: pane.tab.notice
        }

        MessageStage {
            anchors.fill: parent
            visible: pane.tab.page === "messages"
            list: pane.tab.messages.list
        }

        Loader {
            anchors.fill: parent
            active: pane.tab.page === "call"

            sourceComponent: CallStage {
                scene: pane.tab.scene
            }
        }
    }

    // Video comes only while someone can see the call.
    Binding {
        target: pane.tab.scene
        property: "on_screen"
        value: pane.visible && pane.tab.page === "call" && pane.Window.window !== null && pane.Window.window.visibility !== Window.Minimized
    }

    ComposeArea {
        id: compose

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: implicitHeight
        visible: pane.tab.composing
        box: pane.tab.box
    }

    CompletionList {
        x: compose.x + pane.tab.box.field_rect.x
        y: compose.y + pane.tab.box.field_rect.y - height
        width: pane.tab.box.field_rect.width
        height: implicitHeight
        visible: compose.visible && pane.tab.box.completing
        box: pane.tab.box
    }

    DropArea {
        anchors.fill: parent
        keys: ["text/uri-list"]
        onEntered: drag => drag.accepted = pane.tab.drag_entered(drag.urls)
        onExited: pane.tab.drag_left()

        onDropped: drop => {
            pane.tab.dropped(drop.urls)
            drop.acceptProposedAction()
        }
    }
}
