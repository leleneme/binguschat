// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// A change to the account that needs the password. It sends the change, stays open while the ID
// server answers, and shows why it was refused. `fields` lists { label, secret }, and `initial` the
// text each starts with, as the dialog opens.
Dialog {
    id: dialog

    required property SettingsDialog settings
    property int form
    property string explanation
    property string submit_text
    property bool destructive: false
    property var fields: []
    property var initial: []

    readonly property bool waiting: settings.form_waiting

    component Entry: Column {
        id: entry

        required property var modelData

        readonly property alias input: field

        width: parent.width
        spacing: Theme.space_1

        SectionLabel {
            text: entry.modelData.label
        }

        TextField {
            id: field

            width: parent.width
            echoMode: entry.modelData.secret ? TextInput.Password : TextInput.Normal
            enabled: !dialog.waiting
            onAccepted: dialog.submit()
        }
    }

    function input_at(index) {
        return (entries.itemAt(index) as Entry).input
    }

    function submit() {
        const values = []

        for (let index = 0; index < fields.length; ++index) {
            values.push(input_at(index).text)
        }

        settings.submit_form(form, values)
    }

    width: Theme.dialog_width
    closePolicy: waiting ? T.Popup.NoAutoClose : T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside

    onAboutToShow: {
        settings.clear_form_error()

        for (let index = 0; index < fields.length; ++index) {
            input_at(index).text = initial[index] ?? ""
        }
    }

    onOpened: {
        if (fields.length > 0) {
            input_at(0).forceActiveFocus(Qt.TabFocusReason)
        }
    }

    Connections {
        target: dialog.settings

        function onForm_done() {
            if (dialog.opened) {
                dialog.close()
            }
        }

        // Most refusals are the password: it is the field to fix.
        function onForm_failed() {
            if (dialog.opened && dialog.fields.length > 0) {
                const input = dialog.input_at(dialog.fields.length - 1)
                input.forceActiveFocus(Qt.TabFocusReason)
                input.selectAll()
            }
        }
    }

    contentItem: Column {
        spacing: Theme.space_3

        Label {
            width: parent.width
            visible: dialog.explanation !== ""
            text: dialog.explanation
            quiet: true
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        Repeater {
            id: entries

            model: dialog.fields

            Entry { }
        }

        Banner {
            width: parent.width
            visible: dialog.settings.form_error !== ""
            kind: "alert"
            text: dialog.settings.form_error
        }
    }

    footer: DialogButtons {
        Item {
            width: Theme.icon_medium
            height: Theme.control_medium

            Spinner {
                anchors.centerIn: parent
                visible: dialog.waiting
            }
        }

        Button {
            text: qsTr("Cancel")
            available: !dialog.waiting
            tip: qsTr("Waiting for the ID server to answer.")
            onActivated: dialog.close()
        }

        Button {
            text: dialog.submit_text
            variant: dialog.destructive ? "danger" : "primary"
            available: !dialog.waiting
            tip: qsTr("Waiting for the ID server to answer.")
            onActivated: dialog.submit()
        }
    }
}
