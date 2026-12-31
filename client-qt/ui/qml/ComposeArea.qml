// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import Binguschat
import Binguschat.Design

Item {
    id: area

    required property ComposeBox box

    // Past this many lines the field stops growing and scrolls.
    readonly property int max_lines: 10

    readonly property real line_height: Math.ceil(metrics.height)
    readonly property real field_padding: Theme.space_1
    readonly property real one_line: Theme.control_large

    implicitHeight: column.y + column.implicitHeight + area.box.bottom_margin

    FontMetrics {
        id: metrics

        font.pixelSize: Theme.text_body
    }

    Binding {
        target: area.box
        property: "document"
        value: text.textDocument
    }

    Binding {
        target: area.box
        property: "field_height"
        value: area.one_line
    }

    Binding {
        target: area.box
        property: "field_rect"
        value: Qt.rect(column.x + field.x, column.y + field.y, field.width, field.height)
    }

    function leave(forward: bool) {
        text.nextItemInFocusChain(forward).forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
    }

    Connections {
        target: area.box

        function onCursor_requested(position: int) {
            text.cursorPosition = position
        }

        function onFocus_requested() {
            text.forceActiveFocus()
        }
    }

    // Keeps its height while nobody is typing, so the messages do not move.
    Label {
        id: typing

        x: Theme.space_4
        width: area.width - 2 * Theme.space_4
        height: Math.ceil(small_metrics.height) + Theme.space_1
        verticalAlignment: Text.AlignBottom
        size: "small"
        quiet: true
        textFormat: Text.StyledText
        text: area.box.typing
    }

    FontMetrics {
        id: small_metrics

        font.pixelSize: Theme.text_small
    }

    Column {
        id: column

        x: Theme.space_4
        y: typing.height + Theme.space_1
        width: area.width - 2 * Theme.space_4
        spacing: Theme.space_1

        Item {
            width: parent.width
            height: Theme.control_small
            visible: area.box.editing

            Label {
                anchors.left: parent.left
                anchors.right: cancel_edit.left
                anchors.verticalCenter: parent.verticalCenter
                size: "small"
                quiet: true
                text: qsTrId("composer.editing_message_enter_save")
            }

            Button {
                id: cancel_edit

                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                size: "small"
                variant: "quiet"
                text: qsTrId("composer.cancel")
                onActivated: area.box.cancel_edit()
            }
        }

        Item {
            width: parent.width
            height: Theme.control_small
            visible: area.box.replying

            Row {
                anchors.left: parent.left
                anchors.leftMargin: Theme.space_3
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.space_1

                Label {
                    size: "small"
                    quiet: true
                    text: qsTrId("composer.replying")
                }

                Label {
                    size: "small"
                    strong: true
                    color: area.box.reply_color
                    text: "@" + area.box.reply_author
                }
            }

            IconButton {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                size: "small"
                icon_name: "x"
                tip: qsTrId("composer.cancel_reply")
                onActivated: area.box.cancel_reply()
            }
        }

        ListView {
            id: files

            // Nothing is drawn as a highlight; without this its empty item glides after the current row.
            highlightFollowsCurrentItem: false

            readonly property int picture: 120

            width: parent.width
            height: picture + Theme.space_2 + Theme.control_small
            visible: count > 0
            orientation: ListView.Horizontal
            spacing: Theme.space_2
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: area.box.files

            WheelHandler {
                acceptedDevices: PointerDevice.Mouse
                onWheel: (event) => {
                    files.flick(event.angleDelta.y * 8, 0)
                }
            }

            delegate: Item {
                id: card

                required property var modelData

                width: files.picture
                height: files.height

                HoverHandler {
                    id: card_hover
                }

                Rectangle {
                    id: picture

                    width: files.picture
                    height: files.picture
                    radius: Theme.radius_large
                    color: Theme.tile
                    clip: true

                    Image {
                        anchors.fill: parent
                        visible: (card.modelData.picture || card.modelData.video) && !card.modelData.animated
                        source: visible ? card.modelData.url : ""
                        sourceSize.width: files.picture
                        sourceSize.height: files.picture
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                    }

                    AnimatedImage {
                        anchors.fill: parent
                        visible: card.modelData.animated
                        source: visible ? card.modelData.url : ""
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                    }

                    Icon {
                        anchors.centerIn: parent
                        visible: !card.modelData.picture && !card.modelData.video
                        name: "file"
                        color: Theme.text_quiet
                    }

                    Rectangle {
                        anchors.centerIn: parent
                        visible: card.modelData.video
                        width: Theme.control_medium
                        height: width
                        radius: width / 2
                        color: Theme.scrim

                        Icon {
                            anchors.centerIn: parent
                            name: "play"
                            color: Theme.on_scrim
                        }
                    }

                    Rectangle {
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.margins: Theme.space_1
                        width: buttons.implicitWidth
                        height: buttons.implicitHeight
                        radius: height / 2
                        color: Theme.scrim

                        Row {
                            id: buttons

                            IconButton {
                                visible: card.modelData.picture
                                size: "small"
                                variant: "overlay"
                                icon_name: "eye"
                                tip: qsTrId("composer.view")
                                onActivated: area.box.view_file(card.modelData.path)
                            }

                            IconButton {
                                size: "small"
                                variant: "overlay"
                                icon_name: "trash-2"
                                tip: qsTrId("composer.remove")
                                onActivated: area.box.remove_file(card.modelData.path)
                            }
                        }
                    }
                }

                Label {
                    anchors.top: picture.bottom
                    anchors.topMargin: Theme.space_2
                    width: parent.width
                    size: "small"
                    text: card.modelData.name
                }

                Loader {
                    active: card_hover.hovered

                    sourceComponent: ToolTip {
                        parent: card
                        visible: true
                        text: card.modelData.tip
                    }
                }
            }
        }

        Item {
            id: field

            width: parent.width
            height: area?.box?.can_send ? Math.max(area.one_line, scroller.height) : Theme.control_large

            FieldBackground {
                anchors.fill: parent
                focused: text.activeFocus
                hovered: field_hover.hovered
                invalid: area.box.remaining < 0
            }

            HoverHandler {
                id: field_hover
            }

            Label {
                anchors.fill: parent
                anchors.leftMargin: Theme.space_3
                anchors.rightMargin: Theme.space_3
                verticalAlignment: Text.AlignVCenter
                visible: !area.box.can_send
                quiet: true
                text: area.box.blocked_text
            }

            IconButton {
                id: attach

                x: area.field_padding
                y: (area.one_line - height) / 2
                visible: area.box.can_send
                size: "small"
                icon_name: "plus"
                available: area.box.can_attach
                tip: area.box.editing ? qsTrId("composer.files_cannot_added_while")
                    : area.box.can_attach ? qsTrId("composer.attach_files")
                    : qsTrId("composer.at_most_files_per", area.box.max_files)
                onActivated: area.box.request_attach()
            }

            Flickable {
                id: scroller

                anchors.left: attach.right
                anchors.right: counter.visible ? counter.left : gifs.left
                visible: area.box.can_send
                height: Math.min(text.implicitHeight, area.max_lines * area.line_height + text.topPadding + text.bottomPadding)
                contentWidth: width
                contentHeight: text.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                clip: true

                ScrollBar.vertical: ScrollBar {}

                TextArea.flickable: TextArea {
                    id: text

                    leftPadding: Theme.space_2
                    rightPadding: Theme.space_2
                    topPadding: Math.floor((area.one_line - area.line_height) / 2)
                    bottomPadding: Math.ceil((area.one_line - area.line_height) / 2)
                    background: null
                    placeholderText: area.box.placeholder
                    selectionColor: Theme.text_selection
                    selectedTextColor: Theme.on_text_selection
                    textFormat: TextEdit.PlainText
                    persistentSelection: true
                    focus: true

                    onCursorPositionChanged: area.box.set_cursor(cursorPosition, selectionStart, selectionEnd)
                    onSelectionStartChanged: area.box.set_cursor(cursorPosition, selectionStart, selectionEnd)
                    onSelectionEndChanged: area.box.set_cursor(cursorPosition, selectionStart, selectionEnd)

                    // Tab picks the suggestion highlighted, or moves on to the next item.
                    onActiveFocusChanged: if (!activeFocus) area.box.hide_completions()

                    Keys.onPressed: (event) => {
                        if ((event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
                            const forward = event.key === Qt.Key_Tab && !(event.modifiers & Qt.ShiftModifier)

                            if (!(forward && area.box.tab()))
                                area.leave(forward)

                            event.accepted = true
                        } else if (event.matches(StandardKey.Paste)) {
                            event.accepted = area.box.paste()
                        } else if (event.matches(StandardKey.Copy) || event.matches(StandardKey.Cut)) {
                            event.accepted = area.box.copy(event.matches(StandardKey.Cut))
                        } else {
                            event.accepted = area.box.key(event.key, event.modifiers)
                        }
                    }

                    // A line of only emoji is shorter than the text's own; the emoji still sit where
                    // the text would, reaching into the padding below.
                    TwemojiOverlay {
                        x: text.leftPadding
                        y: text.topPadding
                        width: text.contentWidth
                        height: text.contentHeight + text.bottomPadding
                        box: area.box
                        document: text.textDocument
                        font: text.font
                        selection_start: text.selectionStart
                        selection_end: text.selectionEnd
                        ground: Theme.surface
                        field: Theme.field
                        selection_color: text.selectionColor
                    }
                }
            }

            Label {
                id: counter

                anchors.right: gifs.left
                y: (area.one_line - height) / 2
                visible: area.box.can_send && area.box.counter_shown
                size: "small"
                color: area.box.remaining < 0 ? Theme.alert : Theme.text_quiet
                text: area.box.remaining

                HoverHandler {
                    id: counter_hover
                }

                ToolTip {
                    text: area.box.counter_tip
                    visible: counter_hover.hovered
                }
            }

            Button {
                id: gifs

                anchors.right: emoji.left
                y: (area.one_line - height) / 2
                visible: area.box.can_send
                size: "small"
                variant: "quiet"
                text: qsTrId("composer.gif")
                available: !area.box.editing
                tip: area.box.editing ? qsTrId("composer.gifs_cannot_sent_while") : qsTrId("composer.gifs")
                onActivated: {
                    const corner = field.mapToItem(null, field.width, 0)
                    area.box.request_gifs(Qt.point(corner.x, corner.y))
                }
            }

            IconButton {
                id: emoji

                anchors.right: parent.right
                anchors.rightMargin: area.field_padding
                y: (area.one_line - height) / 2
                visible: area.box.can_send
                size: "small"
                icon_name: "smile"
                tip: qsTrId("composer.emoji")
                onActivated: {
                    const corner = field.mapToItem(null, field.width, 0)
                    area.box.request_emoji(Qt.point(corner.x, corner.y))
                }
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: area.box.dropping
        radius: Theme.radius_large
        color: Theme.chosen
        border.width: Theme.focus_width
        border.color: Theme.accent

        Label {
            anchors.centerIn: parent
            strong: true
            text: area.box.drop_text
        }
    }
}
