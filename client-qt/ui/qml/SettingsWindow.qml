// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

Rectangle {
    id: window

    required property SettingsDialog settings

    property bool link_sent
    property string link_address

    color: Theme.surface
    focus: true

    Keys.onEscapePressed: window.settings.close()

    Connections {
        target: window.settings

        function onSign_out_requested() {
            sign_out_dialog.open()
        }

        function onEmail_link_sent(sent, address) {
            window.link_sent = sent
            window.link_address = address
            check_email_dialog.open()
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: Theme.control_large * 6
            color: Theme.surface_side

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    Layout.margins: Theme.space_3
                    spacing: Theme.space_3

                    Avatar {
                        size: Theme.control_large
                        source: window.settings.avatar
                        ring: Theme.surface_side
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0

                        Label {
                            Layout.fillWidth: true
                            text: window.settings.name
                            strong: true
                        }

                        Button {
                            Layout.leftMargin: -Theme.space_3
                            text: qsTr("Edit Profile")
                            variant: "quiet"
                            size: "small"
                            onActivated: window.settings.page = SettingsDialog.Page.PROFILE
                        }
                    }
                }

                Divider {
                    Layout.fillWidth: true
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.margins: Theme.space_2
                    spacing: Theme.space_1

                    SectionLabel {
                        Layout.margins: Theme.space_2
                        text: qsTr("User Settings")
                    }

                    ListRow {
                        Layout.fillWidth: true
                        text: qsTr("My Account")
                        selected: window.settings.page === SettingsDialog.Page.ACCOUNT
                        onClicked: window.settings.page = SettingsDialog.Page.ACCOUNT
                    }

                    ListRow {
                        Layout.fillWidth: true
                        text: qsTr("Profile")
                        selected: window.settings.page === SettingsDialog.Page.PROFILE
                        onClicked: window.settings.page = SettingsDialog.Page.PROFILE
                    }

                    ListRow {
                        Layout.fillWidth: true
                        text: qsTr("Devices")
                        selected: window.settings.page === SettingsDialog.Page.DEVICES
                        onClicked: window.settings.page = SettingsDialog.Page.DEVICES
                    }

                    SectionLabel {
                        Layout.margins: Theme.space_2
                        Layout.topMargin: Theme.space_3
                        text: qsTr("App Settings")
                    }

                    ListRow {
                        Layout.fillWidth: true
                        text: qsTr("Appearance")
                        selected: window.settings.page === SettingsDialog.Page.APPEARANCE
                        onClicked: window.settings.page = SettingsDialog.Page.APPEARANCE
                    }

                    ListRow {
                        Layout.fillWidth: true
                        text: qsTr("Notifications")
                        selected: window.settings.page === SettingsDialog.Page.NOTIFICATIONS
                        onClicked: window.settings.page = SettingsDialog.Page.NOTIFICATIONS
                    }

                    ListRow {
                        Layout.fillWidth: true
                        text: qsTr("Voice & Audio")
                        selected: window.settings.page === SettingsDialog.Page.VOICE
                        onClicked: window.settings.page = SettingsDialog.Page.VOICE
                    }

                    ListRow {
                        Layout.fillWidth: true
                        text: qsTr("System")
                        selected: window.settings.page === SettingsDialog.Page.SYSTEM
                        onClicked: window.settings.page = SettingsDialog.Page.SYSTEM
                    }

                    ListRow {
                        Layout.fillWidth: true
                        Layout.topMargin: Theme.space_3
                        text: qsTr("Log Out")
                        danger: true
                        onClicked: window.settings.confirm_sign_out()
                    }
                }

                Item {
                    Layout.fillHeight: true
                }
            }
        }

        Divider {
            vertical: true
            Layout.fillHeight: true
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: window.settings.page

            AccountPage {
                settings: window.settings
                onEdit_profile: window.settings.page = SettingsDialog.Page.PROFILE
                onEdit_display_name: {
                    window.settings.page = SettingsDialog.Page.PROFILE
                    profile_page.focus_display_name()
                }
                onForm_requested: form => {
                    if (form === SettingsDialog.Form.USERNAME) {
                        username_dialog.open()
                    } else if (form === SettingsDialog.Form.EMAIL) {
                        email_dialog.open()
                    } else if (form === SettingsDialog.Form.PASSWORD) {
                        password_dialog.open()
                    } else if (form === SettingsDialog.Form.RECOVERY_CODE) {
                        recovery_dialog.open()
                    } else {
                        delete_dialog.open()
                    }
                }
            }

            ProfilePage {
                id: profile_page

                settings: window.settings
            }

            DevicesPage {
                settings: window.settings
                onSign_out_everywhere: everywhere_dialog.open()
            }

            AppearancePage {
                settings: window.settings
            }

            NotificationsPage {
                settings: window.settings
            }

            VoicePage {
                settings: window.settings
            }

            SystemPage {
                settings: window.settings
            }
        }
    }

    AccountDialog {
        id: username_dialog

        settings: window.settings
        form: SettingsDialog.Form.USERNAME
        title: qsTr("Change Your Username")
        explanation: qsTr("Usernames have 2–32 characters: a–z, 0–9 and _. You can change it once every 30 days.")
        submit_text: qsTr("Change Username")
        fields: [{ label: qsTr("Username"), secret: false }, { label: qsTr("Current password"), secret: true }]
        initial: [window.settings.username]
    }

    AccountDialog {
        id: email_dialog

        settings: window.settings
        form: SettingsDialog.Form.EMAIL
        title: window.settings.has_email ? qsTr("Change Your Email") : qsTr("Add an Email")
        explanation: window.settings.has_email
            ? qsTr("We send a link to the new address. Your current address stays until you open it.")
            : qsTr("We send a link to the address. It is added once you open it.")
        submit_text: qsTr("Send Link")
        fields: [{ label: window.settings.has_email ? qsTr("New email") : qsTr("Email"), secret: false }, { label: qsTr("Current password"), secret: true }]
    }

    AccountDialog {
        id: password_dialog

        settings: window.settings
        form: SettingsDialog.Form.PASSWORD
        title: qsTr("Change Your Password")
        explanation: qsTr("You are signed out on every device, this one included, and sign in again with the new password.")
        submit_text: qsTr("Change Password")
        fields: [
            { label: qsTr("Current password"), secret: true },
            { label: qsTr("New password"), secret: true },
            { label: qsTr("Confirm new password"), secret: true }
        ]
    }

    AccountDialog {
        id: recovery_dialog

        settings: window.settings
        form: SettingsDialog.Form.RECOVERY_CODE
        title: qsTr("New Recovery Code")
        explanation: qsTr("The code you have now stops working.")
        submit_text: qsTr("Generate")
        fields: [{ label: qsTr("Current password"), secret: true }]
    }

    AccountDialog {
        id: delete_dialog

        settings: window.settings
        form: SettingsDialog.Form.DELETE_ACCOUNT
        title: qsTr("Delete Account")
        explanation: qsTr("This deletes %1 for good and cannot be undone. Guilds keep your messages under a deleted identity.").arg(window.settings.handle)
        submit_text: qsTr("Delete Account")
        destructive: true
        fields: [{ label: qsTr("Type your username"), secret: false }, { label: qsTr("Current password"), secret: true }]
    }

    AccountDialog {
        id: everywhere_dialog

        settings: window.settings
        form: SettingsDialog.Form.SIGN_OUT_EVERYWHERE
        title: qsTr("Log Out Everywhere")
        explanation: qsTr("Every device signed in to your account is logged out, this one included.")
        submit_text: qsTr("Log Out Everywhere")
        destructive: true
        fields: [{ label: qsTr("Current password"), secret: true }]
    }

    Dialog {
        id: check_email_dialog

        width: Theme.dialog_width
        title: qsTr("Check Your Email")

        contentItem: Label {
            text: window.link_sent
                ? qsTr("A confirmation link was sent to %1. Open it to start using the new address.").arg(window.link_address)
                : qsTr("The change was saved, but the email could not be sent right now. Try again later.")
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        footer: DialogButtons {
            Button {
                text: qsTr("OK")
                variant: "primary"
                onActivated: check_email_dialog.close()
            }
        }
    }

    Dialog {
        id: sign_out_dialog

        objectName: "confirm_sign_out"
        width: Theme.dialog_width
        title: qsTr("Log Out")

        onOpened: cancel_sign_out.forceActiveFocus(Qt.TabFocusReason)

        contentItem: Column {
            spacing: Theme.space_3

            Label {
                width: parent.width
                text: window.settings.sign_out_question
                wrapMode: Text.Wrap
                elide: Text.ElideNone
            }

            Label {
                width: parent.width
                text: window.settings.sign_out_detail
                quiet: true
                wrapMode: Text.Wrap
                elide: Text.ElideNone
            }
        }

        footer: DialogButtons {
            Button {
                id: cancel_sign_out

                text: qsTr("Cancel")
                onActivated: sign_out_dialog.close()
            }

            Button {
                objectName: "confirm_sign_out_button"
                text: qsTr("Log Out")
                variant: "danger"
                onActivated: {
                    sign_out_dialog.close()
                    window.settings.sign_out()
                }
            }
        }
    }
}
