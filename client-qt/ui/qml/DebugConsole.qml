// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// The debug window: a filter and Clear over two tabs, Network and Core. Each lists its records, one
// row each with an arrow for its direction (accent when sent), the time, the kind and the summary;
// the list follows new records while scrolled to the bottom. A chosen record's details show beside
// the list: its metadata, then its raw data.
Rectangle {
    id: window

    required property DebugWindow log

    color: Theme.surface

    Shortcut {
        sequence: "F12"
        onActivated: window.log.toggle()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space_3
        spacing: Theme.space_2

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space_2

            TextField {
                Layout.fillWidth: true
                placeholderText: qsTr("Filter")
                text: window.log.filter
                onTextEdited: window.log.filter = text
            }

            Button {
                text: qsTr("Clear")
                onClicked: window.log.clear()
            }
        }

        TabBar {
            Layout.fillWidth: true
            currentIndex: window.log.tab
            onCurrentIndexChanged: window.log.tab = currentIndex

            TabButton {
                text: qsTr("Network")
            }

            TabButton {
                text: qsTr("Core")
            }
        }

        SplitView {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Records {
                SplitView.fillWidth: true
                SplitView.minimumWidth: Theme.dialog_width
                model: window.log.tab === 0 ? window.log.network : window.log.core
            }

            Details {
                SplitView.preferredWidth: parent.width / 2
                SplitView.minimumWidth: Theme.dialog_width / 2
                visible: window.log.details.title !== undefined
            }
        }
    }

    component Records: ListView {
        id: records

        // Nothing is drawn as a highlight; without this its empty item glides after the current row.
        highlightFollowsCurrentItem: false

        property bool following: true

        function follow() {
            if (following) {
                positionViewAtEnd()
            }
        }

        clip: true
        boundsBehavior: Flickable.StopAtBounds
        onCountChanged: Qt.callLater(follow)
        onModelChanged: Qt.callLater(follow)
        onMovementEnded: following = atYEnd
        onContentYChanged: if (moving || verticalBar.pressed) following = atYEnd

        T.ScrollBar.vertical: ScrollBar {
            id: verticalBar
        }

        delegate: T.ItemDelegate {
            id: row

            required property int index
            required property string record_id
            required property bool sent
            required property string time
            required property string kind
            required property string summary

            width: ListView.view.width
            height: Theme.control_small
            leftPadding: Theme.space_2
            rightPadding: Theme.space_2
            hoverEnabled: true
            onClicked: window.log.choose(index)

            contentItem: RowLayout {
                spacing: Theme.space_3

                Label {
                    Layout.preferredWidth: Theme.icon_medium
                    horizontalAlignment: Text.AlignHCenter
                    text: row.sent ? "→" : "←"
                    strong: true
                    color: row.sent ? Theme.accent : Theme.text_quiet
                }

                Label {
                    text: row.time
                    quiet: true
                    font.family: Theme.font_mono
                }

                Label {
                    Layout.preferredWidth: Theme.dialog_width / 3
                    text: row.kind
                }

                Label {
                    Layout.fillWidth: true
                    text: row.summary
                }
            }

            background: Rectangle {
                radius: Theme.radius_small
                color: row.record_id === window.log.chosen ? Theme.chosen : "transparent"

                Tint {
                    radius: parent.radius
                    hovered: row.hovered
                    pressed: row.down
                }
            }
        }
    }

    component Details: ColumnLayout {
        id: details

        spacing: Theme.space_2

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space_3

            Label {
                Layout.fillWidth: true
                text: window.log.details.title ?? ""
                strong: true
                wrapMode: Text.Wrap
                elide: Text.ElideNone
            }

            IconButton {
                Layout.alignment: Qt.AlignTop
                icon_name: "x"
                size: "small"
                tip: qsTr("Close the details")
                onActivated: window.log.close_details()
            }
        }

        SectionLabel {
            Layout.leftMargin: Theme.space_3
            text: qsTr("Metadata")
        }

        ListView {
            // Nothing is drawn as a highlight; without this its empty item glides after the current row.
            highlightFollowsCurrentItem: false

            Layout.fillWidth: true
            Layout.leftMargin: Theme.space_3
            Layout.preferredHeight: Math.min(contentHeight, details.height / 3)
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: window.log.details.fields ?? []

            T.ScrollBar.vertical: ScrollBar { }

            delegate: RowLayout {
                id: field

                required property var modelData

                width: ListView.view.width
                spacing: Theme.space_3

                Label {
                    Layout.preferredWidth: Theme.dialog_width / 3
                    Layout.alignment: Qt.AlignTop
                    text: field.modelData.name
                    quiet: true
                }

                TextEdit {
                    Layout.fillWidth: true
                    text: field.modelData.value
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                    color: Theme.text
                    selectionColor: Theme.text_selection
                    selectedTextColor: Theme.on_text_selection
                    renderType: Text.NativeRendering
                    font.pixelSize: Theme.text_body
                }
            }
        }

        SectionLabel {
            Layout.leftMargin: Theme.space_3
            text: qsTr("Raw data")
        }

        Flickable {
            id: raw

            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: Theme.space_3
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: raw_text.implicitWidth
            contentHeight: raw_text.implicitHeight

            T.ScrollBar.vertical: ScrollBar { }
            T.ScrollBar.horizontal: ScrollBar { }

            TextEdit {
                id: raw_text

                text: window.log.details.raw ?? ""
                readOnly: true
                selectByMouse: true
                color: Theme.text
                selectionColor: Theme.text_selection
                selectedTextColor: Theme.on_text_selection
                renderType: Text.NativeRendering
                font.family: Theme.font_mono
                font.pixelSize: Theme.text_small
            }
        }
    }
}
