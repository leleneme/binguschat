// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// As a card it floats over the window and offers the whole profile; as a window it is the whole profile.
Item {
    id: root

    required property ProfileView profile

    readonly property bool window: profile.window
    readonly property int padding: window ? Theme.space_5 : Theme.space_4

    implicitWidth: window ? Theme.dialog_width : Theme.dialog_width * 3 / 4
    implicitHeight: column.implicitHeight + 2 * padding

    Keys.onEscapePressed: root.profile.close()

    FloatingSurface {
        anchors.fill: parent
        visible: !root.window
    }

    Rectangle {
        anchors.fill: parent
        visible: root.window
        color: Theme.surface
    }

    ColumnLayout {
        id: column

        x: root.padding
        y: root.padding
        width: root.width - 2 * root.padding
        spacing: Theme.space_4

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space_4

            Avatar {
                Layout.alignment: Qt.AlignTop
                size: root.window ? Theme.avatar * 3 : Theme.avatar * 2
                source: root.profile.avatar
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                spacing: Theme.space_1

                Label {
                    Layout.fillWidth: true
                    size: "title"
                    strong: true
                    wrapMode: Text.Wrap
                    textFormat: Text.StyledText
                    text: Emoji.markup(root.profile.name, Theme.text_title)
                }

                Label {
                    Layout.fillWidth: true
                    visible: text !== ""
                    quiet: true
                    wrapMode: Text.Wrap
                    text: root.profile.identity
                }

                Label {
                    Layout.fillWidth: true
                    size: "small"
                    quiet: true
                    text: root.window ? qsTrId("profile.account_on").arg(root.profile.host) : root.profile.host
                }
            }
        }

        Section {
            title: qsTrId("profile.about_me")
            visible: root.profile.bio !== ""

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.StyledText
                text: Emoji.markup(root.profile.bio, Theme.text_body)
            }
        }

        Section {
            title: qsTrId("profile.roles")
            visible: root.profile.roles.length > 0

            Flow {
                Layout.fillWidth: true
                spacing: Theme.space_1

                Repeater {
                    model: root.profile.roles

                    delegate: Rectangle {
                        id: chip

                        required property var modelData

                        width: chip_row.implicitWidth + 2 * Theme.space_2
                        height: Theme.control_small
                        radius: height / 2
                        color: Theme.tile

                        Row {
                            id: chip_row

                            anchors.centerIn: parent
                            spacing: Theme.space_1

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: Theme.space_2 + Theme.space_1 / 2
                                height: width
                                radius: width / 2
                                color: chip.modelData.color.valid ? chip.modelData.color : "transparent"
                                border.width: chip.modelData.color.valid ? 0 : Theme.border_width
                                border.color: Theme.text_quiet
                            }

                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                size: "small"
                                textFormat: Text.StyledText
                                text: Emoji.markup(chip.modelData.name, Theme.text_small)
                            }
                        }
                    }
                }
            }
        }

        Section {
            title: qsTrId("profile.member_since")
            visible: root.profile.joined !== ""

            Label {
                text: root.profile.joined
            }
        }

        Label {
            Layout.fillWidth: true
            visible: text !== ""
            size: "small"
            quiet: true
            wrapMode: Text.Wrap
            text: root.profile.note
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space_2

            Button {
                visible: !root.window
                size: "small"
                variant: "secondary"
                text: qsTrId("profile.view_profile")
                onActivated: root.profile.view_profile()
            }

            Button {
                size: "small"
                variant: root.window ? "secondary" : "quiet"
                text: qsTrId("profile.copy_user_id")
                onActivated: {
                    root.profile.copy_user_id()

                    if (!root.window) {
                        root.profile.close()
                    }
                }
            }

            Item {
                Layout.fillWidth: true
            }

            Button {
                visible: root.window
                variant: "primary"
                text: qsTrId("profile.close")
                onActivated: root.profile.close()
            }
        }
    }

    component Section: ColumnLayout {
        id: section

        property string title
        default property alias content: body.data

        Layout.fillWidth: true
        spacing: Theme.space_1

        SectionLabel {
            text: section.title
        }

        ColumnLayout {
            id: body

            Layout.fillWidth: true
            spacing: 0
        }
    }
}
