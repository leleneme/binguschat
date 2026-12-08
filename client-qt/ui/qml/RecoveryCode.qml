// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Window
import Binguschat.Design

// A new recovery code, shown once, with a way to copy it. It has a window of its own so that it
// stays when the settings close after a password change.
Rectangle {
    id: view

    required property string code
    required property string intro

    implicitWidth: Theme.dialog_width + Theme.space_5 * 2
    implicitHeight: column.implicitHeight + Theme.space_5 * 2
    color: Theme.surface
    focus: true

    Keys.onEscapePressed: Window.window.close()

    Column {
        id: column

        x: Theme.space_5
        y: Theme.space_5
        width: parent.width - Theme.space_5 * 2
        spacing: Theme.space_3

        Label {
            width: parent.width
            text: qsTr("Your new recovery code")
            size: "heading"
            strong: true
        }

        Label {
            width: parent.width
            text: view.intro
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        Row {
            width: parent.width
            spacing: Theme.space_2

            TextField {
                id: field

                width: parent.width - copy.width - parent.spacing
                readOnly: true
                text: view.code
                font.family: Theme.font_mono
                font.pixelSize: Theme.text_heading
            }

            Button {
                id: copy

                text: qsTr("Copy")
                onActivated: {
                    field.selectAll()
                    field.copy()
                }
            }
        }

        Label {
            width: parent.width
            text: qsTr("Keep it somewhere safe, apart from your password: it is shown only this once. With it you can get back into your account if you forget the password.")
            quiet: true
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        Item {
            width: parent.width
            height: Theme.control_medium

            Button {
                anchors.right: parent.right
                text: qsTr("Close")
                variant: "primary"
                onActivated: Window.window.close()
            }
        }
    }
}
