// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// Joining a guild: its address and an optional invite code. When the guild says it moved, the form
// gives way to the question whether to continue at its new address.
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
                text: qsTr("Join a Guild")
            }

            Label {
                Layout.fillWidth: true
                quiet: true
                wrapMode: Text.Wrap
                text: qsTr("Enter the address of the guild you want to join.")
            }
        }

        Field {
            title: qsTr("Address")

            TextField {
                id: address

                objectName: "address"
                Layout.fillWidth: true
                focus: true
                enabled: !window.dialog.busy
                placeholderText: qsTr("guild.example.org")
                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
                text: window.dialog.address
                onTextEdited: window.dialog.address = text
                onAccepted: window.dialog.submit()
            }
        }

        Field {
            title: qsTr("Invite code")

            TextField {
                objectName: "invite"
                Layout.fillWidth: true
                enabled: !window.dialog.busy
                placeholderText: qsTr("Optional")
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
            text: qsTr("Guild Moved")
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("The guild at %1 says its address is now %2.").arg(window.dialog.moved_from).arg(window.dialog.moved_to)
        }

        Label {
            Layout.fillWidth: true
            quiet: true
            wrapMode: Text.Wrap
            text: qsTr("Continue only if you expected it to move.")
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

            text: qsTr("Cancel")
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
            text: window.asking ? qsTr("Continue")
                : window.dialog.busy ? qsTr("Joining…")
                : qsTr("Join")
            available: window.asking || (!window.dialog.busy && window.dialog.address.trim() !== "")
            tip: window.dialog.busy ? qsTr("Waiting for the guild to answer.") : qsTr("Enter the guild's address.")
            onActivated: {
                if (window.asking) {
                    window.dialog.answer_move(true)
                } else {
                    window.dialog.submit()
                }
            }
        }
    }

    // A small heading over its field.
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
