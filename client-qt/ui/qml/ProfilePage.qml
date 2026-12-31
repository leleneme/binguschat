// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

SettingsPage {
    id: page

    required property SettingsDialog settings

    readonly property bool can_save: page.settings.profile_dirty && !page.settings.profile_busy
    readonly property string unavailable_reason: page.settings.profile_busy ? qsTrId("profile_settings.wait_for_last_change") : qsTrId("profile_settings.nothing_has_changed")

    function focus_display_name() {
        display_name.forceActiveFocus(Qt.TabFocusReason)
    }

    title: qsTrId("profile_settings.profile")

    AvatarCropper {
        id: cropper

        settings: page.settings
    }

    Connections {
        target: page.settings

        function onCrop_changed() {
            if (page.settings.crop_source !== "" && !cropper.opened) {
                cropper.open()
            }
        }
    }

    SectionLabel {
        text: qsTrId("profile_settings.avatar")
    }

    RowLayout {
        spacing: Theme.space_4

        Avatar {
            size: Theme.control_large * 2
            source: page.settings.avatar
        }

        ColumnLayout {
            spacing: Theme.space_2

            Button {
                text: qsTrId("profile_settings.change_avatar")
                available: !page.settings.profile_busy
                tip: qsTrId("profile_settings.wait_for_last_change")
                onActivated: page.settings.choose_avatar()
            }

            Button {
                text: qsTrId("profile_settings.remove_avatar")
                available: page.settings.can_remove_avatar
                tip: page.settings.profile_busy ? qsTrId("profile_settings.wait_for_last_change") : qsTrId("profile_settings.you_have_no_avatar")
                onActivated: page.settings.remove_avatar()
            }
        }
    }

    SectionLabel {
        Layout.topMargin: Theme.space_2
        text: qsTrId("profile_settings.display_name")
    }

    TextField {
        id: display_name

        Layout.fillWidth: true
        maximumLength: page.settings.max_display_name
        text: page.settings.display_name_draft
        onTextEdited: page.settings.display_name_draft = text
        onAccepted: {
            if (page.can_save) {
                page.settings.save_profile()
            }
        }
    }

    SectionLabel {
        Layout.topMargin: Theme.space_2
        text: qsTrId("profile_settings.about_me")
    }

    TextArea {
        id: bio

        Layout.fillWidth: true
        Layout.minimumHeight: Theme.control_large * 2
        text: page.settings.bio_draft
        onTextChanged: page.settings.bio_draft = text
        invalid: page.settings.bio_length > page.settings.max_bio
        KeyNavigation.priority: KeyNavigation.BeforeItem
        KeyNavigation.tab: reset
        KeyNavigation.backtab: display_name
    }

    Label {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignRight
        text: qsTrId("profile_settings.length").arg(page.settings.bio_length).arg(page.settings.max_bio)
        size: "small"
        quiet: true
    }

    RowLayout {
        Layout.topMargin: Theme.space_2
        spacing: Theme.space_2

        Label {
            Layout.fillWidth: true
            text: page.settings.profile_status
            color: page.settings.profile_failed ? Theme.alert : Theme.text_quiet
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        Button {
            id: reset

            text: qsTrId("profile_settings.reset")
            available: page.can_save
            tip: page.unavailable_reason
            onActivated: page.settings.reset_profile()
        }

        Button {
            text: qsTrId("profile_settings.save_changes")
            variant: "primary"
            available: page.can_save
            tip: page.unavailable_reason
            onActivated: page.settings.save_profile()
        }
    }
}
