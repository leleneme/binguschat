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
                            text: qsTrId("settings.edit_profile")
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
                        text: qsTrId("settings.user_settings")
                    }

                    ListRow {
                        Layout.fillWidth: true
                        text: qsTrId("settings.my_account")
                        selected: window.settings.page === SettingsDialog.Page.ACCOUNT
                        onClicked: window.settings.page = SettingsDialog.Page.ACCOUNT
                    }

                    ListRow {
                        Layout.fillWidth: true
                        text: qsTrId("settings.profile")
                        selected: window.settings.page === SettingsDialog.Page.PROFILE
                        onClicked: window.settings.page = SettingsDialog.Page.PROFILE
                    }

                    ListRow {
                        Layout.fillWidth: true
                        text: qsTrId("settings.devices")
                        selected: window.settings.page === SettingsDialog.Page.DEVICES
                        onClicked: window.settings.page = SettingsDialog.Page.DEVICES
                    }

                    SectionLabel {
                        Layout.margins: Theme.space_2
                        Layout.topMargin: Theme.space_3
                        text: qsTrId("settings.app_settings")
                    }

                    ListRow {
                        Layout.fillWidth: true
                        text: qsTrId("settings.appearance")
                        selected: window.settings.page === SettingsDialog.Page.APPEARANCE
                        onClicked: window.settings.page = SettingsDialog.Page.APPEARANCE
                    }

                    ListRow {
                        Layout.fillWidth: true
                        text: qsTrId("settings.notifications")
                        selected: window.settings.page === SettingsDialog.Page.NOTIFICATIONS
                        onClicked: window.settings.page = SettingsDialog.Page.NOTIFICATIONS
                    }

                    ListRow {
                        Layout.fillWidth: true
                        text: qsTrId("settings.voice_audio")
                        selected: window.settings.page === SettingsDialog.Page.VOICE
                        onClicked: window.settings.page = SettingsDialog.Page.VOICE
                    }

                    ListRow {
                        Layout.fillWidth: true
                        text: qsTrId("settings.system")
                        selected: window.settings.page === SettingsDialog.Page.SYSTEM
                        onClicked: window.settings.page = SettingsDialog.Page.SYSTEM
                    }

                    ListRow {
                        Layout.fillWidth: true
                        Layout.topMargin: Theme.space_3
                        text: qsTrId("settings.log_out")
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
        title: qsTrId("settings.change_username")
        explanation: qsTrId("settings.usernames_have_2_32")
        submit_text: qsTrId("settings.change_username_confirm")
        fields: [{ label: qsTrId("settings.username"), secret: false }, { label: qsTrId("settings.current_password"), secret: true }]
        initial: [window.settings.username]
    }

    AccountDialog {
        id: email_dialog

        settings: window.settings
        form: SettingsDialog.Form.EMAIL
        title: window.settings.has_email ? qsTrId("settings.change_email") : qsTrId("settings.add_email")
        explanation: window.settings.has_email
            ? qsTrId("settings.we_send_link_new")
            : qsTrId("settings.we_send_link_address")
        submit_text: qsTrId("settings.send_link")
        fields: [{ label: window.settings.has_email ? qsTrId("settings.new_email") : qsTrId("settings.email"), secret: false }, { label: qsTrId("settings.current_password"), secret: true }]
    }

    AccountDialog {
        id: password_dialog

        settings: window.settings
        form: SettingsDialog.Form.PASSWORD
        title: qsTrId("settings.change_password")
        explanation: qsTrId("settings.you_signed_out_on")
        submit_text: qsTrId("settings.change_password_confirm")
        fields: [
            { label: qsTrId("settings.current_password"), secret: true },
            { label: qsTrId("settings.new_password"), secret: true },
            { label: qsTrId("settings.confirm_new_password"), secret: true }
        ]
    }

    AccountDialog {
        id: recovery_dialog

        settings: window.settings
        form: SettingsDialog.Form.RECOVERY_CODE
        title: qsTrId("settings.new_recovery_code")
        explanation: qsTrId("settings.code_you_have_now")
        submit_text: qsTrId("settings.generate")
        fields: [{ label: qsTrId("settings.current_password"), secret: true }]
    }

    AccountDialog {
        id: delete_dialog

        settings: window.settings
        form: SettingsDialog.Form.DELETE_ACCOUNT
        title: qsTrId("settings.delete_account")
        explanation: qsTrId("settings.deletes_for_good_cannot").arg(window.settings.handle)
        submit_text: qsTrId("settings.delete_account")
        destructive: true
        fields: [{ label: qsTrId("settings.type_username"), secret: false }, { label: qsTrId("settings.current_password"), secret: true }]
    }

    AccountDialog {
        id: everywhere_dialog

        settings: window.settings
        form: SettingsDialog.Form.SIGN_OUT_EVERYWHERE
        title: qsTrId("settings.log_out_everywhere")
        explanation: qsTrId("settings.every_device_signed_in")
        submit_text: qsTrId("settings.log_out_everywhere")
        destructive: true
        fields: [{ label: qsTrId("settings.current_password"), secret: true }]
    }

    Dialog {
        id: check_email_dialog

        width: Theme.dialog_width
        title: qsTrId("settings.check_email")

        contentItem: Label {
            text: window.link_sent
                ? qsTrId("settings.confirmation_link_sent_open").arg(window.link_address)
                : qsTrId("settings.change_saved_but_email")
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        footer: DialogButtons {
            Button {
                text: qsTrId("settings.ok")
                variant: "primary"
                onActivated: check_email_dialog.close()
            }
        }
    }

    Dialog {
        id: sign_out_dialog

        objectName: "confirm_sign_out"
        width: Theme.dialog_width
        title: qsTrId("settings.log_out")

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

                text: qsTrId("settings.cancel")
                onActivated: sign_out_dialog.close()
            }

            Button {
                objectName: "confirm_sign_out_button"
                text: qsTrId("settings.log_out")
                variant: "danger"
                onActivated: {
                    sign_out_dialog.close()
                    window.settings.sign_out()
                }
            }
        }
    }
}
