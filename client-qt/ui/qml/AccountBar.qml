// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// The bottom of the channel column. While there is a call: its state (green once connected), the
// channel and guild, and the camera, screen and disconnect buttons. Then the account: the avatar
// with the presence (a click chooses it), the name and @username, and mute, deafen (red while on)
// and settings. A right click on the account offers to copy its ID.
Rectangle {
    id: bar

    required property AccountPanel panel

    readonly property bool in_call: panel.call.phase !== undefined

    implicitHeight: top_line.height + (in_call ? call_row.height + call_line.height : 0) + account_row.height
    color: Theme.surface_side

    Binding {
        target: bar.panel
        property: "account_height"
        value: account_row.height
    }

    Divider {
        id: top_line

        width: parent.width
    }

    Item {
        id: call_row

        anchors.top: top_line.bottom
        width: parent.width
        height: Theme.control_large + Theme.space_3
        visible: bar.in_call

        Column {
            anchors.left: parent.left
            anchors.right: call_buttons.left
            anchors.leftMargin: Theme.space_3
            anchors.rightMargin: Theme.space_2
            anchors.verticalCenter: parent.verticalCenter

            Label {
                width: parent.width
                size: "small"
                strong: true
                color: bar.panel.call.phase === "connected" ? Theme.speaking : Theme.accent
                text: bar.panel.call.text ?? ""
            }

            Label {
                id: where

                width: parent.width
                size: "small"
                quiet: true
                textFormat: Text.StyledText
                text: Emoji.markup(bar.panel.call.where ?? "", Theme.text_small)

                HoverHandler {
                    id: where_hover
                }

                ToolTip {
                    text: bar.panel.call.where ?? ""
                    visible: where_hover.hovered && where.truncated
                    popupType: T.Popup.Window
                }
            }
        }

        Row {
            id: call_buttons

            anchors.right: parent.right
            anchors.rightMargin: Theme.space_3
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space_1

            IconButton {
                readonly property bool on: bar.panel.call.camera ?? false

                icon_name: on ? "video" : "video-off"
                size: "small"
                selected: on
                available: on || (bar.panel.call.camera_tip ?? "") === ""
                tip: !available ? bar.panel.call.camera_tip : on ? qsTr("Turn Off Camera") : qsTr("Turn On Camera")
                onActivated: if (available) bar.panel.camera_toggled()
            }

            IconButton {
                readonly property bool on: bar.panel.call.screen ?? false

                icon_name: "monitor"
                size: "small"
                selected: on
                available: on || (bar.panel.call.screen_tip ?? "") === ""
                tip: !available ? bar.panel.call.screen_tip : on ? qsTr("Stop Sharing") : qsTr("Share Your Screen")
                onActivated: if (available) bar.panel.screen_toggled()
            }

            IconButton {
                icon_name: "phone-off"
                size: "small"
                tip: qsTr("Disconnect")
                onActivated: bar.panel.leave_requested()
            }
        }
    }

    Divider {
        id: call_line

        anchors.top: call_row.bottom
        width: parent.width
        visible: bar.in_call
    }

    Item {
        id: account_row

        anchors.top: bar.in_call ? call_line.bottom : top_line.bottom
        width: parent.width
        height: Theme.control_large + Theme.space_3

        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: point => bar.panel.request_menu(point.scenePosition)
        }

        Avatar {
            id: avatar

            anchors.left: parent.left
            anchors.leftMargin: Theme.space_3
            anchors.verticalCenter: parent.verticalCenter
            size: Theme.control_small
            source: bar.panel.account.picture ?? ""
            presence: bar.panel.account.presence ?? ""
            ring: bar.color

            HoverHandler {
                id: avatar_hover

                cursorShape: Qt.PointingHandCursor
            }

            TapHandler {
                onTapped: {
                    const corner = avatar.mapToItem(null, 0, 0)
                    bar.panel.choose_presence(Qt.point(corner.x, corner.y))
                }
            }

            ToolTip {
                text: bar.panel.account.presence_tip ?? ""
                visible: avatar_hover.hovered
                popupType: T.Popup.Window
            }
        }

        Column {
            anchors.left: avatar.right
            anchors.right: account_buttons.left
            anchors.leftMargin: Theme.space_2
            anchors.rightMargin: Theme.space_2
            anchors.verticalCenter: parent.verticalCenter

            Label {
                width: parent.width
                size: "small"
                strong: true
                textFormat: Text.StyledText
                text: Emoji.markup(bar.panel.account.name ?? "", Theme.text_small)
            }

            Label {
                width: parent.width
                size: "small"
                quiet: true
                text: bar.panel.account.handle ?? ""
            }
        }

        Row {
            id: account_buttons

            anchors.right: parent.right
            anchors.rightMargin: Theme.space_3
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space_1

            IconButton {
                readonly property bool on: bar.panel.muted || bar.panel.deafened

                icon_name: on ? "mic-off" : "mic"
                size: "small"
                variant: on ? "danger" : "plain"
                tip: on ? qsTr("Unmute") : qsTr("Mute")
                onActivated: bar.panel.mute_toggled()
            }

            IconButton {
                icon_name: bar.panel.deafened ? "volume-x" : "headphones"
                size: "small"
                variant: bar.panel.deafened ? "danger" : "plain"
                tip: bar.panel.deafened ? qsTr("Undeafen") : qsTr("Deafen")
                onActivated: bar.panel.deafen_toggled()
            }

            IconButton {
                icon_name: "settings"
                size: "small"
                tip: qsTr("User Settings")
                onActivated: bar.panel.settings_requested()
            }
        }
    }
}
