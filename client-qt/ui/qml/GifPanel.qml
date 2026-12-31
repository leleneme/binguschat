// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

Item {
    id: panel

    required property GifChooser chooser

    function focus_search() {
        if (panel.chooser.can_search) {
            search.forceActiveFocus()
        } else {
            view.forceActiveFocus()
        }
    }

    Connections {
        target: panel.chooser

        function onRestarted() {
            flick.contentY = 0
        }
    }

    TextField {
        id: search

        anchors.left: parent.left
        anchors.right: view.left
        anchors.rightMargin: Theme.space_2
        enabled: panel.chooser.can_search
        opacity: enabled ? 1 : Theme.unavailable_opacity
        placeholderText: panel.chooser.can_search ? qsTr("Search KLIPY") : qsTr("GIF search is not available")
        text: panel.chooser.query
        onTextEdited: panel.chooser.query = text
        onAccepted: panel.chooser.search_now()
    }

    SegmentedControl {
        id: view

        anchors.right: parent.right
        enabled: panel.chooser.can_search
        model: [panel.chooser.query === "" ? qsTr("Trending") : qsTr("Results"), qsTr("Saved")]
        onChosen: (index) => panel.chooser.saved = index === 1

        Binding on current_index {
            value: panel.chooser.saved ? 1 : 0
        }
    }

    Flickable {
        id: flick

        // Tiles start to load this far before they come into view.
        readonly property int margin: 300

        anchors.top: search.bottom
        anchors.topMargin: Theme.space_2
        anchors.bottom: problem.visible && !middle.visible ? problem.top : parent.bottom
        width: parent.width
        contentWidth: width
        contentHeight: panel.chooser.tiles.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        ScrollBar.vertical: ScrollBar {}

        onContentYChanged: {
            if (contentY + height + margin > contentHeight) {
                panel.chooser.load_more()
            }
        }

        Repeater {
            model: panel.chooser.tiles

            delegate: T.AbstractButton {
                id: tile

                required property int index
                required property rect place
                required property string picture
                required property string title
                required property bool saved

                x: place.x
                y: place.y
                width: place.width
                height: place.height
                hoverEnabled: true
                focusPolicy: Qt.TabFocus

                Accessible.name: title

                onClicked: panel.chooser.pick(index)
                Keys.onReturnPressed: panel.chooser.pick(index)
                Keys.onEnterPressed: panel.chooser.pick(index)

                background: Rectangle {
                    radius: Theme.radius_small
                    color: Theme.tile
                }

                contentItem: Item {
                    Loader {
                        anchors.fill: parent
                        active: tile.y + tile.height > flick.contentY - flick.margin && tile.y < flick.contentY + flick.height + flick.margin

                        sourceComponent: GifImage {
                            library: panel.chooser.library
                            source: tile.picture
                            radius: Theme.radius_small
                        }
                    }

                    Tint {
                        anchors.fill: parent
                        radius: Theme.radius_small
                        ink: "white"
                        hovered: tile.hovered
                        pressed: tile.down
                    }

                    FocusRing {
                        visible: tile.visualFocus
                        control_radius: Theme.radius_small
                    }

                    Rectangle {
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.margins: Theme.space_1
                        width: star.width
                        height: star.height
                        radius: height / 2
                        color: Theme.scrim
                        visible: tile.hovered || star.hovered || star.visualFocus || tile.visualFocus

                        IconButton {
                            id: star

                            size: "small"
                            variant: "overlay"
                            icon_name: tile.saved ? "star-filled" : "star"
                            tip: tile.saved ? qsTr("Remove from Saved") : qsTr("Save")
                            onActivated: panel.chooser.toggle_saved(tile.index)
                        }
                    }
                }
            }
        }
    }

    // In place of the tiles when there are none.
    Item {
        id: middle

        anchors.fill: flick
        visible: panel.chooser.tiles.height === 0

        Spinner {
            anchors.centerIn: parent
            visible: panel.chooser.loading
        }

        Label {
            anchors.centerIn: parent
            visible: !panel.chooser.loading && panel.chooser.problem === ""
            quiet: true
            text: panel.chooser.empty_text
        }
    }

    Row {
        id: problem

        anchors.horizontalCenter: parent.horizontalCenter
        y: middle.visible ? flick.y + (flick.height - height) / 2 : parent.height - height
        height: Theme.control_large
        spacing: Theme.space_3
        visible: panel.chooser.problem !== ""

        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: panel.chooser.problem
        }

        Button {
            anchors.verticalCenter: parent.verticalCenter
            size: "small"
            text: qsTr("Try Again")
            onActivated: panel.chooser.retry()
        }
    }
}
