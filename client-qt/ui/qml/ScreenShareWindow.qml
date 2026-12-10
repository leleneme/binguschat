// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// Choosing how to share the screen: a preview of it on the left, and on the right the resolution, the
// frame rate, what to favor when the connection is short, and which applications' sound goes with
// it. The bitrates wait under Advanced.
Rectangle {
    id: window

    required property ScreenShareDialog dialog

    property bool advanced: false

    readonly property real preview_width: Theme.preview_width + Theme.space_6 * 4
    readonly property real options_width: Theme.dialog_width - Theme.space_6 * 2 + Theme.space_4

    implicitWidth: preview_width + options_width + 3 * Theme.space_5
    implicitHeight: Math.max(left_column.y + left_column.implicitHeight, right_column.y + right_column.implicitHeight) + Theme.space_5 + buttons.implicitHeight
    color: Theme.surface
    focus: true

    Keys.onEscapePressed: window.dialog.close()

    ColumnLayout {
        id: left_column

        x: Theme.space_5
        y: Theme.space_5
        width: window.preview_width
        spacing: Theme.space_4

        Label {
            Layout.fillWidth: true
            size: "heading"
            strong: true
            text: qsTr("Share Your Screen")
        }

        Rectangle {
            id: preview_frame

            Layout.fillWidth: true
            Layout.preferredHeight: width * 9 / 16
            radius: Theme.radius_large
            color: Theme.tile

            VideoItem {
                id: preview

                anchors.fill: parent
                radius: Theme.radius_large
                visible: window.dialog.ready

                Component.onCompleted: window.dialog.attach_preview(preview)
            }

            Column {
                anchors.centerIn: parent
                visible: !window.dialog.ready
                spacing: Theme.space_2

                Spinner {
                    anchors.horizontalCenter: parent.horizontalCenter
                }

                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    quiet: true
                    text: qsTr("Waiting for the picture…")
                }
            }
        }

        Field {
            visible: window.dialog.sources.length > 0
            title: qsTr("Share")

            ComboBox {
                objectName: "screen_source"
                Layout.fillWidth: true
                model: window.dialog.sources
                currentIndex: window.dialog.source
                onActivated: index => window.dialog.source = index
            }
        }
    }

    ColumnLayout {
        id: right_column

        x: window.preview_width + 2 * Theme.space_5
        y: left_column.y + preview_frame.y
        width: window.options_width
        spacing: Theme.space_4

        Field {
            title: qsTr("Resolution")
            detail: window.dialog.source_size === "" ? "" : qsTr("Source is %1").arg(window.dialog.source_size)

            SegmentedControl {
                objectName: "screen_resolution"
                Layout.fillWidth: true
                model: [qsTr("720p"), qsTr("1080p"), qsTr("1440p"), qsTr("Source")]
                current_index: window.dialog.resolution
                onChosen: index => window.dialog.resolution = index
            }
        }

        Field {
            title: qsTr("Frame rate")

            SegmentedControl {
                objectName: "screen_fps"
                Layout.fillWidth: true
                model: [qsTr("15 fps"), qsTr("30 fps"), qsTr("60 fps")]
                current_index: window.dialog.rate
                onChosen: index => window.dialog.rate = index
            }
        }

        Field {
            title: qsTr("When the connection is short")

            SegmentedControl {
                Layout.fillWidth: true
                model: [qsTr("Clearer text"), qsTr("Smoother motion")]
                current_index: window.dialog.motion ? 1 : 0
                onChosen: index => window.dialog.motion = index === 1
            }

            Label {
                Layout.fillWidth: true
                Layout.topMargin: Theme.space_1
                size: "small"
                quiet: true
                wrapMode: Text.Wrap
                text: window.dialog.motion
                    ? qsTr("Keeps motion fluid, with a softer picture.")
                    : qsTr("Keeps text sharp, with fewer frames.")
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Theme.space_2

            Switch {
                objectName: "screen_audio"
                Layout.fillWidth: true
                text: qsTr("Share application audio")
                enabled: window.dialog.audio_available
                checked: window.dialog.audio
                onToggled: window.dialog.audio = checked
            }

            Label {
                Layout.fillWidth: true
                visible: !window.dialog.audio_available
                size: "small"
                quiet: true
                text: qsTr("Not available on this system yet.")
            }

            Rectangle {
                objectName: "screen_audio_apps"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(Theme.row_height * 4, apps_list.contentHeight) + 2 * Theme.space_1
                visible: window.dialog.audio_available
                enabled: window.dialog.audio
                opacity: enabled ? 1 : Theme.unavailable_opacity
                radius: Theme.radius_small
                color: Theme.field
                border.width: Theme.border_width
                border.color: Theme.border

                ListView {
                    id: apps_list

                    // Nothing is drawn as a highlight; without this its empty item glides after the current row.
                    highlightFollowsCurrentItem: false

                    anchors.fill: parent
                    anchors.margins: Theme.space_1
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: window.dialog.apps

                    T.ScrollBar.vertical: ScrollBar { }

                    header: AppRow {
                        width: ListView.view.width
                        name: qsTr("All applications")
                        icon: "image://icon/volume-2?color=" + Theme.text
                        chosen: window.dialog.all_apps
                        onToggled: chosen => window.dialog.all_apps = chosen
                    }

                    delegate: AppRow {
                        required property var modelData

                        width: ListView.view.width
                        name: modelData.name
                        icon: modelData.icon
                        chosen: window.dialog.all_apps || modelData.chosen
                        available: !window.dialog.all_apps
                        note: modelData.playing ? "" : qsTr("Not playing anything right now.")
                        onToggled: chosen => window.dialog.choose_app(modelData.key, chosen)
                    }

                    footer: Label {
                        width: ListView.view.width
                        height: visible ? Theme.row_height : 0
                        visible: window.dialog.apps.length === 0
                        leftPadding: Theme.space_2
                        verticalAlignment: Text.AlignVCenter
                        size: "small"
                        quiet: true
                        text: qsTr("No other application is playing sound.")
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                visible: window.dialog.audio_available
                size: "small"
                quiet: true
                wrapMode: Text.Wrap
                text: qsTr("Never Binguschat's own sound, so the call is not heard twice.")
            }
        }

        // A disclosure: the bitrates stay out of the way unless asked for.
        Button {
            Layout.alignment: Qt.AlignLeft
            Layout.leftMargin: -Theme.space_3
            variant: "quiet"
            size: "small"
            text: qsTr("Advanced")
            icon_name: window.advanced ? "chevron-down" : "chevron-right"
            onActivated: window.advanced = !window.advanced
        }

        Field {
            visible: window.advanced
            title: qsTr("Bitrate")

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space_3

                TextField {
                    id: kbps

                    objectName: "screen_kbps"
                    Layout.preferredWidth: Theme.control_large * 3
                    rightPadding: Theme.space_3 + unit.implicitWidth + Theme.space_2
                    enabled: !window.dialog.automatic
                    opacity: enabled ? 1 : Theme.unavailable_opacity
                    horizontalAlignment: TextInput.AlignRight
                    inputMethodHints: Qt.ImhDigitsOnly
                    validator: IntValidator { bottom: 1; top: window.dialog.max_kbps }
                    text: window.dialog.kbps
                    onEditingFinished: {
                        window.dialog.kbps = parseInt(text) || window.dialog.min_kbps
                        text = Qt.binding(() => window.dialog.kbps)
                    }

                    Label {
                        id: unit

                        anchors.right: parent.right
                        anchors.rightMargin: Theme.space_3
                        anchors.verticalCenter: parent.verticalCenter
                        quiet: true
                        text: qsTr("kbps")
                    }
                }

                CheckBox {
                    text: qsTr("Automatic")
                    checked: window.dialog.automatic
                    onToggled: window.dialog.automatic = checked
                }

                Item {
                    Layout.fillWidth: true
                }
            }
        }

        Field {
            visible: window.advanced
            title: qsTr("Audio bitrate")

            ComboBox {
                objectName: "screen_audio_kbps"
                Layout.preferredWidth: Theme.control_large * 4
                enabled: window.dialog.audio
                model: window.dialog.audio_rates
                currentIndex: window.dialog.audio_rate
                onActivated: index => window.dialog.audio_rate = index
            }
        }
    }

    DialogButtons {
        id: buttons

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom

        Button {
            text: qsTr("Cancel")
            onActivated: window.dialog.close()
        }

        Button {
            objectName: "go_live"
            variant: "primary"
            icon_name: "monitor"
            text: qsTr("Go Live")
            available: window.dialog.ready
            tip: qsTr("Waiting for the picture.")
            onActivated: window.dialog.go_live()
        }
    }

    // A small heading over what it sets, with a quiet detail beside it.
    component Field: ColumnLayout {
        id: field

        property string title
        property string detail
        default property alias content: body.data

        Layout.fillWidth: true
        spacing: Theme.space_1

        RowLayout {
            Layout.fillWidth: true

            SectionLabel {
                text: field.title
            }

            Item {
                Layout.fillWidth: true
            }

            Label {
                visible: field.detail !== ""
                size: "small"
                quiet: true
                text: field.detail
            }
        }

        ColumnLayout {
            id: body

            Layout.fillWidth: true
            spacing: 0
        }
    }

    // An application whose sound can go with the screen; the whole row toggles it.
    component AppRow: Item {
        id: row

        property string name
        property string icon
        property string note
        property bool chosen
        property bool available: true

        signal toggled(bool chosen)

        implicitHeight: Theme.row_height
        opacity: available ? 1 : Theme.unavailable_opacity

        // Sees the pointer over text that takes hover events itself.
        HoverHandler {
            id: area_hover

            enabled: row.available
        }

        MouseArea {
            id: area

            anchors.fill: parent
            enabled: row.available
            hoverEnabled: true
            onClicked: row.toggled(!row.chosen)
        }

        Rectangle {
            anchors.fill: parent
            radius: Theme.radius_small
            color: Theme.text
            opacity: area_hover.hovered ? Theme.hover_tint : 0
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Theme.space_2
            anchors.rightMargin: Theme.space_2
            spacing: Theme.space_2

            CheckBox {
                enabled: row.available
                checked: row.chosen
                onToggled: row.toggled(checked)
            }

            Image {
                Layout.preferredWidth: Theme.icon_small
                Layout.preferredHeight: Theme.icon_small
                source: row.icon
                sourceSize: Qt.size(Theme.icon_small * 2, Theme.icon_small * 2)
                smooth: true
            }

            Label {
                Layout.fillWidth: true
                text: row.name
            }

            Label {
                visible: row.note !== ""
                size: "small"
                quiet: true
                text: qsTr("Silent")
            }
        }

        Loader {
            active: row.note !== "" && area_hover.hovered

            sourceComponent: ToolTip {
                parent: row
                visible: true
                text: row.note
            }
        }
    }
}
