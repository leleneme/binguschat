// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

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

    title: qsTrId("account.my_account")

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
                    text: qsTrId("account.edit_profile")
                    onActivated: page.edit_profile()
                }
            }

            Divider {
                Layout.fillWidth: true
            }

            Detail {
                title: qsTrId("account.display_name")
                value: page.settings.display_name_text

                Button {
                    text: qsTrId("account.edit")
                    onActivated: page.edit_display_name()
                }
            }

            Detail {
                title: qsTrId("account.username")
                value: page.settings.username

                Button {
                    text: qsTrId("account.edit")
                    onActivated: page.form_requested(SettingsDialog.Form.USERNAME)
                }
            }

            Detail {
                title: qsTrId("account.email")
                value: page.settings.email_text

                Button {
                    visible: page.settings.has_email
                    variant: "quiet"
                    text: page.settings.email_shown ? qsTrId("account.hide") : qsTrId("account.show")
                    onActivated: page.settings.toggle_email_shown()
                }

                Button {
                    text: page.settings.has_email ? qsTrId("account.edit") : qsTrId("account.add")
                    onActivated: page.form_requested(SettingsDialog.Form.EMAIL)
                }
            }
        }
    }

    Divider {
        Layout.fillWidth: true
    }

    Label {
        text: qsTrId("account.password_security")
        strong: true
    }

    Button {
        text: qsTrId("account.change_password")
        onActivated: page.form_requested(SettingsDialog.Form.PASSWORD)
    }

    Hint {
        text: qsTrId("account.changing_password_signs_you")
    }

    SectionLabel {
        text: qsTrId("account.recovery_code")
    }

    Hint {
        text: qsTrId("account.gets_you_back_into")
    }

    Button {
        text: qsTrId("account.generate_new_recovery_code")
        onActivated: page.form_requested(SettingsDialog.Form.RECOVERY_CODE)
    }

    Divider {
        Layout.fillWidth: true
    }

    Label {
        text: qsTrId("account.account_removal")
        strong: true
    }

    Hint {
        text: qsTrId("account.deleting_account_cannot_undone")
    }

    Button {
        variant: "danger"
        text: qsTrId("account.delete_account")
        onActivated: page.form_requested(SettingsDialog.Form.DELETE_ACCOUNT)
    }
}
