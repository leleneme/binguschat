// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

Rectangle {
    id: window

    required property JoinDialog dialog

    readonly property bool asking: dialog.moved_to !== ""

    implicitWidth: Theme.dialog_width + Theme.space_6
    implicitHeight: (asking ? question.implicitHeight : form.implicitHeight) + 2 * Theme.space_5 + buttons.implicitHeight
    color: Theme.surface
    focus: true

    Keys.onEscapePressed: {
        if (window.asking) {
            window.dialog.answer_move(false)
        } else {
            window.dialog.close()
        }
    }

    onAskingChanged: {
        if (asking) {
            stay.forceActiveFocus(Qt.OtherFocusReason)
        } else {
            address.forceActiveFocus(Qt.OtherFocusReason)
        }
    }

    ColumnLayout {
        id: form

        x: Theme.space_5
        y: Theme.space_5
        width: window.width - 2 * Theme.space_5
        visible: !window.asking
        spacing: Theme.space_4

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Theme.space_1

            Label {
                Layout.fillWidth: true
                size: "heading"
                strong: true
                text: qsTrId("join.join_guild")
            }

            Label {
                Layout.fillWidth: true
                quiet: true
                wrapMode: Text.Wrap
                text: qsTrId("join.enter_address_guild_you")
            }
        }

        Field {
            title: qsTrId("join.address")

            TextField {
                id: address

                objectName: "address"
                Layout.fillWidth: true
                focus: true
                enabled: !window.dialog.busy
                placeholderText: qsTrId("join.guild_example_org")
                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
                text: window.dialog.address
                onTextEdited: window.dialog.address = text
                onAccepted: window.dialog.submit()
            }
        }

        Field {
            title: qsTrId("join.invite_code")

            TextField {
                objectName: "invite"
                Layout.fillWidth: true
                enabled: !window.dialog.busy
                placeholderText: qsTrId("join.optional")
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                text: window.dialog.invite
                onTextEdited: window.dialog.invite = text
                onAccepted: window.dialog.submit()
            }
        }

        Banner {
            objectName: "form_error"
            Layout.fillWidth: true
            visible: window.dialog.message !== ""
            kind: "alert"
            text: window.dialog.message
        }
    }

    ColumnLayout {
        id: question

        x: Theme.space_5
        y: Theme.space_5
        width: window.width - 2 * Theme.space_5
        visible: window.asking
        spacing: Theme.space_2

        Label {
            Layout.fillWidth: true
            size: "heading"
            strong: true
            text: qsTrId("join.guild_moved")
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTrId("join.guild_at_says_address").arg(window.dialog.moved_from).arg(window.dialog.moved_to)
        }

        Label {
            Layout.fillWidth: true
            quiet: true
            wrapMode: Text.Wrap
            text: qsTrId("join.continue_only_if_you")
        }
    }

    DialogButtons {
        id: buttons

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom

        Item {
            width: Theme.icon_medium
            height: Theme.control_medium

            Spinner {
                anchors.centerIn: parent
                visible: window.dialog.busy && !window.asking
            }
        }

        Button {
            id: stay

            text: qsTrId("join.cancel")
            onActivated: {
                if (window.asking) {
                    window.dialog.answer_move(false)
                } else {
                    window.dialog.close()
                }
            }
        }

        Button {
            objectName: "join"
            variant: "primary"
            text: window.asking ? qsTrId("join.continue")
                : window.dialog.busy ? qsTrId("join.joining")
                : qsTrId("join.join")
            available: window.asking || (!window.dialog.busy && window.dialog.address.trim() !== "")
            tip: window.dialog.busy ? qsTrId("join.waiting_for_guild_answer") : qsTrId("join.enter_guild_address")
            onActivated: {
                if (window.asking) {
                    window.dialog.answer_move(true)
                } else {
                    window.dialog.submit()
                }
            }
        }
    }

    component Field: ColumnLayout {
        id: field

        property string title
        default property alias content: body.data

        Layout.fillWidth: true
        spacing: Theme.space_1

        SectionLabel {
            text: field.title
        }

        ColumnLayout {
            id: body

            Layout.fillWidth: true
            spacing: 0
        }
    }
}
