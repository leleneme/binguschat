// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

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
            text: window.dialog.editing ? qsTrId("screen.share_settings") : qsTrId("screen.share_screen")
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
                    text: qsTrId("screen.waiting_for_picture")
                }
            }
        }

        Field {
            visible: window.dialog.sources.length > 0
            title: qsTrId("screen.share")

            ComboBox {
                objectName: "screen_source"
                Layout.fillWidth: true
                model: window.dialog.sources
                currentIndex: window.dialog.source
                onActivated: index => window.dialog.source = index
            }
        }

        CheckBox {
            objectName: "screen_change_source"
            visible: window.dialog.editing && window.dialog.picker
            text: qsTrId("screen.choose_another_screen_window")
            checked: window.dialog.change_source
            onToggled: window.dialog.change_source = checked
        }
    }

    ColumnLayout {
        id: right_column

        x: window.preview_width + 2 * Theme.space_5
        y: left_column.y + preview_frame.y
        width: window.options_width
        spacing: Theme.space_4

        Field {
            title: qsTrId("screen.resolution")
            detail: window.dialog.source_size === "" ? "" : qsTrId("screen.source_resolution").arg(window.dialog.source_size)

            SegmentedControl {
                objectName: "screen_resolution"
                Layout.fillWidth: true
                model: [qsTrId("screen.720p"), qsTrId("screen.1080p"), qsTrId("screen.1440p"), qsTrId("screen.source_option")]
                current_index: window.dialog.resolution
                onChosen: index => window.dialog.resolution = index
            }
        }

        Field {
            title: qsTrId("screen.frame_rate")

            SegmentedControl {
                objectName: "screen_fps"
                Layout.fillWidth: true
                model: [qsTrId("screen.15_fps"), qsTrId("screen.30_fps"), qsTrId("screen.60_fps")]
                current_index: window.dialog.rate
                onChosen: index => window.dialog.rate = index
            }
        }

        Field {
            title: qsTrId("screen.when_connection_short")

            SegmentedControl {
                Layout.fillWidth: true
                model: [qsTrId("screen.clearer_text"), qsTrId("screen.smoother_motion")]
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
                    ? qsTrId("screen.keeps_motion_fluid_with")
                    : qsTrId("screen.keeps_text_sharp_with")
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Theme.space_2

            Switch {
                objectName: "screen_audio"
                Layout.fillWidth: true
                text: qsTrId("screen.share_application_audio")
                enabled: window.dialog.audio_available
                checked: window.dialog.audio
                onToggled: window.dialog.audio = checked
            }

            Label {
                Layout.fillWidth: true
                visible: !window.dialog.audio_available
                size: "small"
                quiet: true
                text: qsTrId("screen.not_available_on_system")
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
                        name: qsTrId("screen.all_applications")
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
                        note: modelData.playing ? "" : qsTrId("screen.not_playing_anything_right")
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
                        text: qsTrId("screen.no_other_application_playing")
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                visible: window.dialog.audio_available
                size: "small"
                quiet: true
                wrapMode: Text.Wrap
                text: qsTrId("screen.never_binguschat_own_sound")
            }
        }

        Button {
            Layout.alignment: Qt.AlignLeft
            Layout.leftMargin: -Theme.space_3
            variant: "quiet"
            size: "small"
            text: qsTrId("screen.advanced")
            icon_name: window.advanced ? "chevron-down" : "chevron-right"
            onActivated: window.advanced = !window.advanced
        }

        Field {
            visible: window.advanced
            title: qsTrId("screen.bitrate")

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
                        text: qsTrId("screen.kbps_unit")
                    }
                }

                CheckBox {
                    text: qsTrId("screen.automatic")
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
            title: qsTrId("screen.audio_bitrate")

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
            text: qsTrId("screen.cancel")
            onActivated: window.dialog.close()
        }

        Button {
            objectName: "go_live"
            variant: "primary"
            icon_name: window.dialog.editing ? "check" : "monitor"
            text: window.dialog.editing ? qsTrId("screen.apply") : qsTrId("screen.go_live")
            available: window.dialog.ready
            tip: qsTrId("screen.waiting_for_picture_tip")
            onActivated: window.dialog.go_live()
        }
    }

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

    // The whole row toggles it.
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
                text: qsTrId("screen.silent")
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
