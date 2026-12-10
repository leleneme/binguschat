// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// The header across the messages, like a browser's: back and forward; the tabs, which share the
// width and scroll sideways once they no longer fit, each with its guild's icon; a new tab; then the
// channel's pins, the member list's toggle and search. A tab closes with its cross or a middle
// click, and is dragged to move it.
Rectangle {
    id: bar

    required property TabStrip strip

    readonly property int tab_min_width: Theme.control_large * 3
    readonly property int search_width: width < Theme.control_large * 18 ? Theme.control_large * 3 : Theme.control_large * 5

    implicitWidth: history.width + tab_min_width + tools.width - search.width + Theme.control_large * 3 + Theme.space_2 * 3
    implicitHeight: Theme.control_small
    color: Theme.surface_side

    Binding {
        target: bar.strip
        property: "pins_corner"
        // In the scene; the header moves only when it is resized.
        value: bar.width >= 0 && tools.x >= 0 ? pins.mapToItem(null, pins.width, pins.height) : Qt.point(0, 0)
    }

    Row {
        id: history

        anchors.left: parent.left
        anchors.leftMargin: Theme.space_2
        anchors.verticalCenter: parent.verticalCenter

        IconButton {
            icon_name: "chevron-left"
            size: "small"
            tip: qsTr("Back (Alt+Left)")
            available: bar.strip.can_go_back
            onActivated: bar.strip.back_requested()
        }

        IconButton {
            icon_name: "chevron-right"
            size: "small"
            tip: qsTr("Forward (Alt+Right)")
            available: bar.strip.can_go_forward
            onActivated: bar.strip.forward_requested()
        }
    }

    ListView {
        id: tabs

        anchors.left: history.right
        anchors.right: tools.left
        anchors.leftMargin: Theme.space_2
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        orientation: ListView.Horizontal
        interactive: false
        clip: true
        model: bar.strip.rows
        currentIndex: bar.strip.current
        highlightFollowsCurrentItem: false

        readonly property real tab_width: count > 0 ? Math.max(bar.tab_min_width, Math.floor(width / count)) : 0

        // Where the pointer is while a tab is dragged, or -1: near either end, the tabs scroll along.
        property real drag_x: -1

        function show_current() {
            positionViewAtIndex(currentIndex, ListView.Contain)
        }

        onCurrentIndexChanged: Qt.callLater(show_current)
        onWidthChanged: Qt.callLater(show_current)

        WheelHandler {
            onWheel: event => {
                const delta = event.angleDelta.x !== 0 ? event.angleDelta.x : event.angleDelta.y
                tabs.contentX = Math.max(0, Math.min(tabs.contentWidth - tabs.width, tabs.contentX - delta))
            }
        }

        ScrollBar.horizontal: ScrollBar { }

        Timer {
            readonly property real edge: Theme.control_large

            interval: 16
            repeat: true
            running: tabs.drag_x >= 0 && (tabs.drag_x < edge || tabs.drag_x > tabs.width - edge)
            onTriggered: {
                const step = tabs.drag_x < edge ? -(edge - tabs.drag_x) / 2 : (tabs.drag_x - tabs.width + edge) / 2
                tabs.contentX = Math.max(0, Math.min(tabs.contentWidth - tabs.width, tabs.contentX + step))
            }
        }

        delegate: Item {
            id: tab

            required property int index
            required property string title
            required property string tip
            required property string initials
            required property color color
            required property bool faded

            readonly property bool current: index === bar.strip.current

            width: tabs.tab_width
            height: tabs.height
            z: pointer.drag_from >= 0 ? 1 : 0

            Rectangle {
                anchors.fill: parent
                color: tab.current ? Theme.surface : "transparent"

                Tint {
                    hovered: pointer_hover.hovered && !tab.current
                }
            }

            Divider {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                vertical: true
                height: parent.height - Theme.space_3
                visible: !tab.current && tab.index + 1 !== bar.strip.current && tab.index + 1 < tabs.count
            }

            // Sees the pointer over text that takes hover events itself.
            HoverHandler {
                id: pointer_hover
            }

            MouseArea {
                id: pointer

                property int drag_from: -1

                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                onPressed: mouse => {
                    if (mouse.button === Qt.LeftButton) {
                        drag_from = tab.index
                        bar.strip.select(tab.index)
                    }
                }
                onReleased: {
                    drag_from = -1
                    tabs.drag_x = -1
                }
                onCanceled: {
                    drag_from = -1
                    tabs.drag_x = -1
                }
                onClicked: mouse => {
                    if (mouse.button === Qt.MiddleButton && bar.strip.closable) {
                        bar.strip.close(tab.index)
                    }
                }
                onPositionChanged: mouse => {
                    if (drag_from < 0) {
                        return
                    }

                    tabs.drag_x = mapToItem(tabs, mouse.x, 0).x

                    const point = mapToItem(tabs.contentItem, mouse.x, height / 2)
                    const target = tabs.indexAt(point.x, point.y)

                    if (target >= 0 && target !== tab.index) {
                        bar.strip.move(tab.index, target)
                    }
                }
            }

            IconButton {
                id: close

                anchors.left: parent.left
                anchors.leftMargin: Theme.space_1
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.icon_medium
                height: Theme.icon_medium
                icon_name: "x"
                size: "small"
                tip: qsTr("Close Tab (Ctrl+W)")
                visible: bar.strip.closable && (tab.current || pointer_hover.hovered || hovered)
                onActivated: bar.strip.close(tab.index)
            }

            Row {
                readonly property real room: tab.width - 2 * (Theme.icon_medium + Theme.space_2)

                anchors.centerIn: parent
                spacing: Theme.space_2

                GuildIcon {
                    id: icon

                    anchors.verticalCenter: parent.verticalCenter
                    visible: tab.initials !== ""
                    size: Theme.icon_medium
                    initials: tab.initials
                    fill: tab.color
                    opacity: tab.faded ? Theme.unavailable_opacity : 1
                }

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, parent.room - (icon.visible ? icon.width + parent.spacing : 0))
                    textFormat: Text.StyledText
                    text: Emoji.markup(tab.title, Theme.text_small)
                    size: "small"
                    strong: tab.current
                    quiet: !tab.current
                }
            }

            Loader {
                active: pointer_hover.hovered && !close.hovered && tab.tip !== ""

                sourceComponent: ToolTip {
                    parent: tab
                    visible: true
                    text: tab.tip
                    y: parent.height + Theme.space_1
                    popupType: T.Popup.Window
                }
            }
        }
    }

    Row {
        id: tools

        anchors.right: parent.right
        anchors.rightMargin: Theme.space_2
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.space_1

        IconButton {
            icon_name: "plus"
            size: "small"
            tip: qsTr("New Tab (Ctrl+T)")
            onActivated: bar.strip.new_tab_requested()
        }

        Item {
            width: Theme.space_2
            height: 1
        }

        IconButton {
            id: pins

            icon_name: "pin"
            size: "small"
            tip: qsTr("Pinned Messages")
            available: bar.strip.pins_available
            onActivated: bar.strip.open_pins()
        }

        IconButton {
            icon_name: "sidebar"
            size: "small"
            tip: qsTr("Member List (Ctrl+U)")
            selected: bar.strip.members_shown
            onActivated: bar.strip.members_toggled()
        }

        TextField {
            id: search

            anchors.verticalCenter: parent.verticalCenter
            width: bar.search_width
            height: Theme.control_small - Theme.space_1
            leftPadding: Theme.space_2
            rightPadding: Theme.space_2 + Theme.icon_small + Theme.space_1
            font.pixelSize: Theme.text_small
            placeholderText: bar.strip.search_hint
            text: bar.strip.search_text
            onTextEdited: bar.strip.search_text = text
            onAccepted: bar.strip.search_requested()
            Keys.onEscapePressed: bar.strip.search_closed()

            Connections {
                target: bar.strip

                function onSearch_focus_requested() {
                    search.forceActiveFocus()
                }
            }

            IconButton {
                anchors.right: parent.right
                anchors.rightMargin: Theme.space_1
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.icon_medium
                height: Theme.icon_medium
                size: "small"
                icon_name: search.text === "" ? "search" : "x"
                tip: search.text === "" ? "" : qsTr("Close Search")
                onActivated: {
                    bar.strip.search_closed()
                    search.forceActiveFocus()
                }
            }

            ToolTip {
                text: qsTr("Search the messages of this guild. Press Enter to search, Escape to close.\n\n"
                           + "from:name  messages by a member\n"
                           + "mentions:name  messages that mention a member\n"
                           + "in:#channel  messages in a channel\n"
                           + "has:image or has:file  messages with pictures or files\n\n"
                           + "Quotes keep names with spaces and exact phrases together: from:Lena \"good morning\".\n"
                           + "OR and -word also work.")
                visible: search.hovered && !search.activeFocus
                y: parent.height + Theme.space_1
                x: parent.width - implicitWidth
                popupType: T.Popup.Window
            }
        }
    }
}
