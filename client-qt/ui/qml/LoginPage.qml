// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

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
                        text: qsTrId("login.sign_in_binguschat")
                    }

                    Label {
                        Layout.fillWidth: true
                        quiet: true
                        text: qsTrId("login.with_account_on").arg(page.form.host)
                    }
                }

                Banner {
                    Layout.fillWidth: true
                    visible: page.form.message !== ""
                    kind: "alert"
                    text: page.form.message
                }

                Field {
                    title: qsTrId("login.email_username")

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
                    title: qsTrId("login.password")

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
                    text: page.form.busy ? qsTrId("login.signing_in") : qsTrId("login.sign_in")
                    available: page.form.can_submit
                    tip: page.form.busy ? qsTrId("login.waiting_for_id_server") : qsTrId("login.enter_email_username_password")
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

                Button {
                    id: disclosure

                    objectName: "advanced"
                    Layout.alignment: Qt.AlignLeft
                    Layout.leftMargin: -Theme.space_3
                    variant: "quiet"
                    size: "small"
                    text: qsTrId("login.advanced")
                    icon_name: page.advanced ? "chevron-down" : "chevron-right"
                    enabled: !page.form.busy
                    onActivated: page.advanced = !page.advanced

                    Accessible.description: page.advanced ? qsTrId("login.expanded") : qsTrId("login.collapsed")
                }

                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: page.advanced ? issuer_field.implicitHeight : 0
                    Layout.topMargin: page.advanced ? 0 : -Theme.space_4
                    clip: true
                    opacity: page.advanced ? 1 : 0
                    visible: Layout.preferredHeight > 0

                    Field {
                        id: issuer_field

                        width: parent.width
                        title: qsTrId("login.identity_provider")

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
