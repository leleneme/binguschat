// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// A new invite's code is shown once.
GuildTablePage {
    id: page

    required property GuildInvites invites

    title: qsTrId("guild_invites.invites")
    list: invites
    columns: [
        { title: qsTrId("guild_invites.created_by"), role: "by", weight: 3 },
        { title: qsTrId("guild_invites.uses_left"), role: "uses", weight: 2 },
        { title: qsTrId("guild_invites.expires"), role: "expires", weight: 3 },
        { title: qsTrId("guild_invites.created"), role: "created", weight: 3 }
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
        text: qsTrId("guild_invites.revoke")
        variant: "danger"
        available: page.invites.current >= 0
        tip: available ? "" : qsTrId("guild_invites.choose_invite_first")
        onActivated: revoke_dialog.open()
    }

    Button {
        text: qsTrId("guild_invites.create_invite")
        variant: "primary"
        onActivated: create_dialog.open()
    }

    ConfirmDialog {
        id: revoke_dialog

        title: qsTrId("guild_invites.revoke_invite")
        message: qsTrId("guild_invites.revoke_invite_nobody_can")
        confirm_text: qsTrId("guild_invites.revoke")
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
        title: qsTrId("guild_invites.create_invite_title")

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
                    text: qsTrId("guild_invites.uses")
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
                    text: qsTrId("guild_invites.expires_after")
                }

                ComboBox {
                    id: expiry

                    Layout.fillWidth: true
                    model: page.invites.expiries
                }
            }

            Hint {
                Layout.topMargin: Theme.space_2
                text: qsTrId("guild_invites.uses_hint")
            }
        }

        footer: DialogButtons {
            Button {
                text: qsTrId("guild_invites.cancel")
                onActivated: create_dialog.close()
            }

            Button {
                text: qsTrId("guild_invites.create_invite_title")
                variant: "primary"
                available: create_dialog.ready
                tip: available ? "" : qsTrId("guild_invites.enter_number_uses_from")
                onActivated: create_dialog.create()
            }
        }
    }

    Dialog {
        id: created_dialog

        property string address
        property string code

        width: Theme.dialog_width + Theme.control_large * 2
        title: qsTrId("guild_invites.invite_created")

        contentItem: ColumnLayout {
            spacing: Theme.space_2

            Hint {
                text: qsTrId("guild_invites.give_both_person_you")
            }

            SectionLabel {
                Layout.topMargin: Theme.space_2
                text: qsTrId("guild_invites.guild_address")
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
                    text: qsTrId("guild_invites.copy")
                    onActivated: {
                        address_field.selectAll()
                        address_field.copy()
                    }
                }
            }

            SectionLabel {
                Layout.topMargin: Theme.space_2
                text: qsTrId("guild_invites.invite_code")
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
                    text: qsTrId("guild_invites.copy")
                    onActivated: {
                        code_field.selectAll()
                        code_field.copy()
                    }
                }
            }
        }

        footer: DialogButtons {
            Button {
                text: qsTrId("guild_invites.done")
                variant: "primary"
                onActivated: created_dialog.close()
            }
        }
    }
}
