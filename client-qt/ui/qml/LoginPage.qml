// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// The window while signed out: a card in its middle with the sign-in form. The ID server is the
// build's default unless changed under Advanced.
Rectangle {
    id: page

    required property LoginForm form

    property bool advanced: false

    color: Theme.surface_side

    Connections {
        target: page.form

        function onFailed() {
            password.forceActiveFocus(Qt.OtherFocusReason)
            password.selectAll()
        }
    }

    Flickable {
        anchors.fill: parent
        contentWidth: width
        contentHeight: Math.max(height, card.height + 2 * Theme.space_6)
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        Rectangle {
            id: card

            anchors.centerIn: parent
            width: Theme.dialog_width
            height: content.implicitHeight + 2 * Theme.space_6
            radius: Theme.radius_large
            color: Theme.surface_raised
            border.width: Theme.border_width
            border.color: Theme.border

            ColumnLayout {
                id: content

                x: Theme.space_6
                y: Theme.space_6
                width: card.width - 2 * Theme.space_6
                spacing: Theme.space_4

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.bottomMargin: Theme.space_1
                    spacing: Theme.space_1

                    Label {
                        Layout.fillWidth: true
                        size: "title"
                        strong: true
                        text: qsTr("Sign in to Binguschat")
                    }

                    Label {
                        Layout.fillWidth: true
                        quiet: true
                        text: qsTr("With your account on %1").arg(page.form.host)
                    }
                }

                Banner {
                    Layout.fillWidth: true
                    visible: page.form.message !== ""
                    kind: "alert"
                    text: page.form.message
                }

                Field {
                    title: qsTr("Email or username")

                    TextField {
                        id: login

                        objectName: "login"
                        Layout.fillWidth: true
                        focus: true
                        enabled: !page.form.busy
                        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                        text: page.form.login
                        onTextEdited: page.form.login = text
                        onAccepted: page.form.submit()
                    }
                }

                Field {
                    title: qsTr("Password")

                    TextField {
                        id: password

                        objectName: "password"
                        Layout.fillWidth: true
                        enabled: !page.form.busy
                        echoMode: TextInput.Password
                        text: page.form.password
                        onTextEdited: page.form.password = text
                        onAccepted: page.form.submit()
                    }
                }

                Button {
                    objectName: "submit"
                    Layout.fillWidth: true
                    Layout.topMargin: Theme.space_1
                    variant: "primary"
                    size: "large"
                    text: page.form.busy ? qsTr("Signing in…") : qsTr("Sign In")
                    available: page.form.can_submit
                    tip: page.form.busy ? qsTr("Waiting for the ID server to answer.") : qsTr("Enter your email or username and password.")
                    onActivated: page.form.submit()

                    Spinner {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.right: parent.right
                        anchors.rightMargin: Theme.space_4
                        visible: page.form.busy
                        ink: Theme.on_accent
                    }
                }

                Divider {
                    Layout.fillWidth: true
                }

                // A disclosure: the ID server stays out of the way unless asked for.
                Button {
                    id: disclosure

                    objectName: "advanced"
                    Layout.alignment: Qt.AlignLeft
                    Layout.leftMargin: -Theme.space_3
                    variant: "quiet"
                    size: "small"
                    text: qsTr("Advanced")
                    icon_name: page.advanced ? "chevron-down" : "chevron-right"
                    enabled: !page.form.busy
                    onActivated: page.advanced = !page.advanced

                    Accessible.description: page.advanced ? qsTr("Expanded") : qsTr("Collapsed")
                }

                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: page.advanced ? issuer_field.implicitHeight : 0
                    Layout.topMargin: page.advanced ? 0 : -Theme.space_4
                    clip: true
                    opacity: page.advanced ? 1 : 0
                    visible: Layout.preferredHeight > 0

                    Behavior on Layout.preferredHeight {
                        NumberAnimation { duration: Theme.glide; easing.type: Theme.easing }
                    }

                    Behavior on Layout.topMargin {
                        NumberAnimation { duration: Theme.glide; easing.type: Theme.easing }
                    }

                    Behavior on opacity {
                        NumberAnimation { duration: Theme.glide }
                    }

                    Field {
                        id: issuer_field

                        width: parent.width
                        title: qsTr("Identity provider")

                        TextField {
                            objectName: "issuer"
                            Layout.fillWidth: true
                            enabled: !page.form.busy && page.advanced
                            placeholderText: page.form.default_issuer
                            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
                            text: page.form.issuer
                            onTextEdited: page.form.issuer = text
                            onAccepted: page.form.submit()
                        }
                    }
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
