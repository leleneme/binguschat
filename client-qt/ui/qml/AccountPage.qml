// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// Who the account is, how to change it, its password and recovery code, and removing it.
SettingsPage {
    id: page

    required property SettingsDialog settings

    signal edit_profile
    signal edit_display_name
    signal form_requested(int form)

    component Detail: RowLayout {
        id: detail

        property string title
        property string value
        default property alias buttons: actions.data

        Layout.fillWidth: true
        spacing: Theme.space_2

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Theme.space_1

            SectionLabel {
                text: detail.title
            }

            Label {
                Layout.fillWidth: true
                text: detail.value
            }
        }

        RowLayout {
            id: actions

            spacing: Theme.space_2
        }
    }

    title: qsTr("My Account")

    Card {
        Layout.fillWidth: true

        contentItem: ColumnLayout {
            spacing: Theme.space_4

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space_4

                Avatar {
                    size: Theme.control_large * 2
                    source: page.settings.avatar
                    ring: Theme.surface_raised
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space_1

                    Label {
                        Layout.fillWidth: true
                        text: page.settings.name
                        size: "heading"
                        strong: true
                    }

                    Label {
                        Layout.fillWidth: true
                        text: page.settings.handle
                        quiet: true
                    }
                }

                Button {
                    text: qsTr("Edit Profile")
                    onActivated: page.edit_profile()
                }
            }

            Divider {
                Layout.fillWidth: true
            }

            Detail {
                title: qsTr("Display Name")
                value: page.settings.display_name_text

                Button {
                    text: qsTr("Edit")
                    onActivated: page.edit_display_name()
                }
            }

            Detail {
                title: qsTr("Username")
                value: page.settings.username

                Button {
                    text: qsTr("Edit")
                    onActivated: page.form_requested(SettingsDialog.Form.USERNAME)
                }
            }

            Detail {
                title: qsTr("Email")
                value: page.settings.email_text

                Button {
                    visible: page.settings.has_email
                    variant: "quiet"
                    text: page.settings.email_shown ? qsTr("Hide") : qsTr("Show")
                    onActivated: page.settings.toggle_email_shown()
                }

                Button {
                    text: page.settings.has_email ? qsTr("Edit") : qsTr("Add")
                    onActivated: page.form_requested(SettingsDialog.Form.EMAIL)
                }
            }
        }
    }

    Divider {
        Layout.fillWidth: true
    }

    Label {
        text: qsTr("Password and Security")
        strong: true
    }

    Button {
        text: qsTr("Change Password…")
        onActivated: page.form_requested(SettingsDialog.Form.PASSWORD)
    }

    Hint {
        text: qsTr("Changing your password signs you out on every device, this one included.")
    }

    SectionLabel {
        text: qsTr("Recovery Code")
    }

    Hint {
        text: qsTr("Gets you back into your account if you forget your password. A new code replaces the old one.")
    }

    Button {
        text: qsTr("Generate New Recovery Code…")
        onActivated: page.form_requested(SettingsDialog.Form.RECOVERY_CODE)
    }

    Divider {
        Layout.fillWidth: true
    }

    Label {
        text: qsTr("Account Removal")
        strong: true
    }

    Hint {
        text: qsTr("Deleting your account cannot be undone. Your username is held for three months, then anyone may take it.")
    }

    Button {
        variant: "danger"
        text: qsTr("Delete Account…")
        onActivated: page.form_requested(SettingsDialog.Form.DELETE_ACCOUNT)
    }
}
