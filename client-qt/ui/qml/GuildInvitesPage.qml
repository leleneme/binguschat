// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// The invites that can still be used, to create and revoke them. A new invite's code is shown once.
GuildTablePage {
    id: page

    required property GuildInvites invites

    title: qsTr("Invites")
    list: invites
    columns: [
        { title: qsTr("Created By"), role: "by", weight: 3 },
        { title: qsTr("Uses Left"), role: "uses", weight: 2 },
        { title: qsTr("Expires"), role: "expires", weight: 3 },
        { title: qsTr("Created"), role: "created", weight: 3 }
    ]

    Connections {
        target: page.invites

        function onCreated(address, code) {
            created_dialog.address = address
            created_dialog.code = code
            created_dialog.open()
        }
    }

    Button {
        text: qsTr("Revoke")
        variant: "danger"
        available: page.invites.current >= 0
        tip: available ? "" : qsTr("Choose an invite first.")
        onActivated: revoke_dialog.open()
    }

    Button {
        text: qsTr("Create Invite…")
        variant: "primary"
        onActivated: create_dialog.open()
    }

    ConfirmDialog {
        id: revoke_dialog

        title: qsTr("Revoke Invite")
        message: qsTr("Revoke this invite? Nobody can use it after this.")
        confirm_text: qsTr("Revoke")
        onConfirmed: page.invites.revoke()
    }

    Dialog {
        id: create_dialog

        readonly property int uses: parseInt(uses_field.text)
        readonly property bool ready: uses_field.acceptableInput

        function create() {
            if (ready) {
                page.invites.create(uses, expiry.currentIndex)
                close()
            }
        }

        width: Theme.dialog_width
        title: qsTr("Create Invite")

        onAboutToShow: {
            uses_field.text = "1"
            expiry.currentIndex = page.invites.default_expiry
        }

        onOpened: uses_field.forceActiveFocus(Qt.TabFocusReason)

        contentItem: ColumnLayout {
            spacing: Theme.space_2

            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: Theme.space_4
                rowSpacing: Theme.space_3

                Label {
                    text: qsTr("Uses")
                }

                TextField {
                    id: uses_field

                    Layout.fillWidth: true
                    inputMethodHints: Qt.ImhDigitsOnly
                    validator: IntValidator {
                        bottom: 1
                        top: 1000
                    }
                    invalid: text !== "" && !acceptableInput
                    onAccepted: create_dialog.create()
                }

                Label {
                    text: qsTr("Expires after")
                }

                ComboBox {
                    id: expiry

                    Layout.fillWidth: true
                    model: page.invites.expiries
                }
            }

            Hint {
                Layout.topMargin: Theme.space_2
                text: qsTr("An invite can be used 1 to 1000 times. Invites never give roles.")
            }
        }

        footer: DialogButtons {
            Button {
                text: qsTr("Cancel")
                onActivated: create_dialog.close()
            }

            Button {
                text: qsTr("Create Invite")
                variant: "primary"
                available: create_dialog.ready
                tip: available ? "" : qsTr("Enter a number of uses from 1 to 1000.")
                onActivated: create_dialog.create()
            }
        }
    }

    Dialog {
        id: created_dialog

        property string address
        property string code

        width: Theme.dialog_width + Theme.control_large * 2
        title: qsTr("Invite Created")

        contentItem: ColumnLayout {
            spacing: Theme.space_2

            Hint {
                text: qsTr("Give both to the person you invite. They enter them under Join Guild. The code is shown only now.")
            }

            SectionLabel {
                Layout.topMargin: Theme.space_2
                text: qsTr("Guild Address")
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space_2

                TextField {
                    id: address_field

                    Layout.fillWidth: true
                    readOnly: true
                    text: created_dialog.address
                }

                Button {
                    text: qsTr("Copy")
                    onActivated: {
                        address_field.selectAll()
                        address_field.copy()
                    }
                }
            }

            SectionLabel {
                Layout.topMargin: Theme.space_2
                text: qsTr("Invite Code")
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space_2

                TextField {
                    id: code_field

                    Layout.fillWidth: true
                    readOnly: true
                    text: created_dialog.code
                    font.family: Theme.font_mono
                }

                Button {
                    text: qsTr("Copy")
                    onActivated: {
                        code_field.selectAll()
                        code_field.copy()
                    }
                }
            }
        }

        footer: DialogButtons {
            Button {
                text: qsTr("Done")
                variant: "primary"
                onActivated: created_dialog.close()
            }
        }
    }
}
