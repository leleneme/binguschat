// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

Item {
    id: panel

    required property EmojiPicker picker
    readonly property EmojiChooser chooser: picker.chooser
    readonly property bool at_gifs: tabs.currentIndex === 1

    readonly property int cell: Theme.control_large
    readonly property int picture: Theme.control_small
    readonly property int visible_rows: 8
    readonly property int padding: Theme.space_3

    // Changing the skin tone rebuilds the list where it was.
    property bool keep_place: false
    property bool choosing_tone: false

    implicitWidth: categories.width + Theme.space_2 + list.width + 2 * padding
    implicitHeight: tabs.height + search_row.height + list.height + footer.height + 3 * Theme.space_2 + 2 * padding

    function reveal(lines: var) {
        if (lines.row === undefined) {
            return
        }

        if (lines.heading >= 0) {
            list.positionViewAtIndex(lines.heading, ListView.Contain)
        }

        list.positionViewAtIndex(lines.row, ListView.Contain)
    }

    function show_category(category: int) {
        let line = panel.chooser.line_of_category(category)

        if (line >= 0) {
            list.positionViewAtIndex(line, ListView.Beginning)
        }
    }

    function choose_tone(tone: int) {
        let place = list.contentY
        panel.keep_place = true
        panel.chooser.choose_tone(tone)
        panel.keep_place = false
        list.contentY = place
        panel.choosing_tone = false
        search.forceActiveFocus()
    }

    function show_tab() {
        if (panel.at_gifs) {
            panel.picker.gifs.show()
            gifs.focus_search()
        } else {
            search.forceActiveFocus()
        }
    }

    Connections {
        target: panel.chooser

        function onOpened() {
            panel.choosing_tone = false
            list.positionViewAtBeginning()
            tabs.currentIndex = panel.picker.at_gifs ? 1 : 0
            panel.show_tab()
        }

        function onRebuilt() {
            if (!panel.keep_place) {
                list.positionViewAtBeginning()
            }
        }
    }

    FloatingSurface {
        anchors.fill: parent
    }

    TabBar {
        id: tabs

        x: panel.padding
        y: panel.padding
        width: panel.width - 2 * panel.padding

        TabButton {
            text: qsTrId("emoji.emoji")
            onClicked: panel.show_tab()
        }

        TabButton {
            visible: panel.picker.with_gifs
            text: qsTrId("emoji.gifs")
            onClicked: panel.show_tab()
        }
    }

    Item {
        id: search_row

        visible: !panel.at_gifs

        anchors.top: tabs.bottom
        anchors.topMargin: Theme.space_2
        x: panel.padding
        width: panel.width - 2 * panel.padding
        height: Theme.control_medium

        TextField {
            id: search

            anchors.left: parent.left
            anchors.right: tone.left
            anchors.rightMargin: Theme.space_2
            placeholderText: qsTrId("emoji.search_emoji")
            text: panel.chooser.query
            onTextEdited: panel.chooser.query = text

            Keys.onPressed: (event) => {
                let shift = (event.modifiers & Qt.ShiftModifier) !== 0

                switch (event.key) {
                case Qt.Key_Left:
                case Qt.Key_Right:
                    if (text !== "") {
                        return
                    }
                    // Fall through: with nothing typed, they move through the emoji.
                case Qt.Key_Up:
                case Qt.Key_Down:
                case Qt.Key_PageUp:
                case Qt.Key_PageDown:
                    panel.reveal(panel.chooser.move(event.key))
                    event.accepted = true
                    break
                case Qt.Key_Return:
                case Qt.Key_Enter:
                    panel.chooser.pick_current(shift)
                    event.accepted = true
                    break
                }
            }
        }

        ToneButton {
            id: tone

            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            source: panel.chooser.tones[panel.chooser.tone].source
            tip: qsTrId("emoji.skin_tone")
            selected: panel.choosing_tone
            onClicked: panel.choosing_tone = !panel.choosing_tone
        }

        FloatingSurface {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: tones.implicitWidth + 2 * Theme.space_1
            height: tones.implicitHeight + 2 * Theme.space_1
            radius: Theme.radius_small
            visible: panel.choosing_tone

            Row {
                id: tones

                anchors.centerIn: parent

                Repeater {
                    model: panel.chooser.tones

                    delegate: ToneButton {
                        required property var modelData
                        required property int index

                        source: modelData.source
                        tip: modelData.title
                        selected: index === panel.chooser.tone
                        onClicked: panel.choose_tone(index)
                    }
                }
            }
        }
    }

    Column {
        id: categories

        visible: !panel.at_gifs
        anchors.top: search_row.bottom
        anchors.topMargin: Theme.space_2
        x: panel.padding

        Repeater {
            model: panel.chooser.categories

            delegate: Column {
                id: entry

                required property var modelData

                IconButton {
                    visible: !entry.modelData.custom
                    size: "small"
                    icon_name: entry.modelData.icon
                    tip: entry.modelData.title
                    selected: entry.modelData.category === panel.chooser.category
                    onActivated: panel.show_category(entry.modelData.category)
                }

                // The guild's own emoji: its picture stands for the tab, and a line sets it apart.
                IconButton {
                    id: guild_tab

                    visible: !!entry.modelData.custom
                    size: "small"
                    tip: entry.modelData.title
                    selected: entry.modelData.category === panel.chooser.category
                    onActivated: panel.show_category(entry.modelData.category)

                    GuildIcon {
                        anchors.centerIn: parent
                        size: Theme.icon_small
                        initials: entry.modelData.initials ?? ""
                        picture: entry.modelData.picture ?? ""
                        fill: entry.modelData.color ?? Theme.accent
                        enabled: false
                    }
                }

                Divider {
                    visible: !!entry.modelData.custom
                    width: guild_tab.width
                    height: Theme.border_width + Theme.space_2
                    color: "transparent"

                    Divider {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Theme.icon_small
                    }
                }
            }
        }
    }

    ListView {
        id: list

        visible: !panel.at_gifs

        // Nothing is drawn as a highlight; without this its empty item glides after the current row.
        highlightFollowsCurrentItem: false

        anchors.top: search_row.bottom
        anchors.topMargin: Theme.space_2
        anchors.left: categories.right
        anchors.leftMargin: Theme.space_2
        width: panel.chooser.columns * panel.cell + Theme.space_3
        height: panel.visible_rows * panel.cell
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: panel.chooser.lines

        ScrollBar.vertical: ScrollBar {}

        onContentYChanged: panel.chooser.top_line_changed(indexAt(0, contentY + 1))

        delegate: Item {
            id: line

            required property bool heading
            required property string title
            required property var cells

            width: list.width
            height: heading ? Theme.control_small : panel.cell

            SectionLabel {
                anchors.verticalCenter: parent.verticalCenter
                x: Theme.space_1
                visible: line.heading
                text: line.title
            }

            Rectangle {
                readonly property int chosen: line.heading ? -1 : line.cells.findIndex(cell => cell.index === panel.chooser.current)

                visible: chosen >= 0
                x: chosen * panel.cell
                width: panel.cell
                height: panel.cell
                radius: Theme.radius_small
                color: Theme.chosen
            }

            Row {
                visible: !line.heading

                Repeater {
                    model: line.cells

                    delegate: Item {
                        id: slot

                        required property var modelData

                        readonly property string picture: modelData.custom ? panel.chooser.picture_of(modelData.hash, panel.chooser.pictures) : modelData.source

                        width: panel.cell
                        height: panel.cell

                        Image {
                            anchors.fill: parent
                            visible: !slot.modelData.animated
                            fillMode: Image.Pad
                            sourceSize.width: panel.picture
                            sourceSize.height: panel.picture
                            source: slot.modelData.animated ? "" : slot.picture
                            asynchronous: true
                        }

                        AnimatedEmoji {
                            anchors.centerIn: parent
                            visible: slot.modelData.animated
                            width: panel.picture
                            height: panel.picture
                            source: slot.modelData.animated ? slot.picture : ""
                        }
                    }
                }
            }

            MouseArea {
                readonly property int cell: containsMouse ? Math.floor(mouseX / panel.cell) : -1

                anchors.fill: parent
                enabled: !line.heading
                hoverEnabled: true
                onCellChanged: {
                    if (cell >= 0 && cell < line.cells.length)
                        panel.chooser.point_at(line.cells[cell].index);
                }
                onClicked: mouse => {
                    if (cell >= 0 && cell < line.cells.length)
                        panel.chooser.pick(line.cells[cell].index, (mouse.modifiers & Qt.ShiftModifier) !== 0);
                }
            }
        }
    }

    Item {
        id: footer

        visible: !panel.at_gifs
        anchors.top: list.bottom
        anchors.topMargin: Theme.space_2
        x: panel.padding
        width: panel.width - 2 * panel.padding
        height: Theme.control_large

        Image {
            id: preview

            anchors.verticalCenter: parent.verticalCenter
            width: panel.picture
            height: panel.picture
            sourceSize.width: panel.picture
            sourceSize.height: panel.picture
            visible: panel.chooser.current >= 0 && !panel.chooser.current_animated
            source: panel.chooser.current_animated ? "" : panel.chooser.current_source
        }

        AnimatedEmoji {
            anchors.verticalCenter: parent.verticalCenter
            width: panel.picture
            height: panel.picture
            visible: panel.chooser.current >= 0 && panel.chooser.current_animated
            source: panel.chooser.current_animated ? panel.chooser.current_source : ""
        }

        Column {
            anchors.left: panel.chooser.current >= 0 ? preview.right : parent.left
            anchors.leftMargin: panel.chooser.current >= 0 ? Theme.space_2 : Theme.space_1
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter

            Label {
                width: parent.width
                strong: panel.chooser.current >= 0
                quiet: panel.chooser.current < 0
                text: panel.chooser.current_title
            }

            Label {
                width: parent.width
                visible: text !== ""
                size: "small"
                quiet: true
                text: panel.chooser.current_detail
            }
        }
    }

    GifPanel {
        id: gifs

        anchors.top: tabs.bottom
        anchors.topMargin: Theme.space_2
        anchors.bottom: parent.bottom
        anchors.bottomMargin: panel.padding
        x: panel.padding
        width: panel.width - 2 * panel.padding
        visible: panel.at_gifs
        chooser: panel.picker.gifs
    }

    component ToneButton: T.AbstractButton {
        id: tone_button

        property string source
        property string tip
        property bool selected: false

        implicitWidth: Theme.control_medium
        implicitHeight: Theme.control_medium
        hoverEnabled: true
        focusPolicy: Qt.TabFocus

        Accessible.name: tip

        background: Rectangle {
            radius: height / 2
            color: tone_button.selected ? Theme.chosen : "transparent"

            Tint {
                radius: parent.radius
                hovered: tone_button.hovered
                pressed: tone_button.down
            }

            FocusRing {
                visible: tone_button.visualFocus
                control_radius: parent.radius
            }
        }

        contentItem: Item {
            Image {
                anchors.centerIn: parent
                width: Theme.icon_medium
                height: Theme.icon_medium
                sourceSize.width: Theme.icon_medium
                sourceSize.height: Theme.icon_medium
                source: tone_button.source
            }
        }

        ToolTip {
            text: tone_button.tip
            visible: tone_button.hovered
        }
    }
}
