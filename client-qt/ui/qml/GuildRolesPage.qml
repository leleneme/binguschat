// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// The roles from highest to lowest on the left; the chosen one's name, color and permissions on the
// right.
GuildPage {
    id: page

    required property GuildRoles roles

    property int pending_role: -1

    function choose(index) {
        if (index === roles.current) {
            return
        }

        if (roles.dirty) {
            pending_role = index
            discard_dialog.open()
        } else {
            roles.select(index)
        }
    }

    title: qsTr("Roles")

    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: Theme.space_4

        ColumnLayout {
            Layout.fillHeight: true
            Layout.preferredWidth: Theme.control_large * 6
            Layout.maximumWidth: Theme.control_large * 6
            spacing: Theme.space_2

            PickList {
                Layout.fillWidth: true
                Layout.fillHeight: true
                title: qsTr("Roles")
                model: page.roles.roles

                IconButton {
                    icon_name: "plus"
                    size: "small"
                    tip: qsTr("New Role")
                    onActivated: create_dialog.open()
                }

                IconButton {
                    icon_name: "arrow-up"
                    size: "small"
                    tip: qsTr("Move Up")
                    available: page.roles.can_move_up
                    onActivated: page.roles.move(1)
                }

                IconButton {
                    icon_name: "arrow-down"
                    size: "small"
                    tip: qsTr("Move Down")
                    available: page.roles.can_move_down
                    onActivated: page.roles.move(-1)
                }

                IconButton {
                    icon_name: "trash-2"
                    size: "small"
                    tip: qsTr("Delete Role")
                    available: page.roles.can_delete
                    onActivated: delete_dialog.open()
                }

                delegate: SwatchRow {
                    required property var modelData
                    required property int index

                    width: ListView.view.width
                    text: modelData.name
                    swatch: modelData.color
                    muted: !modelData.manageable
                    selected: index === page.roles.current
                    onClicked: page.choose(index)
                }
            }

            Hint {
                text: qsTr("Higher roles outrank lower ones. Members are listed under their highest role.")
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.roles.has_role
            spacing: Theme.space_3

            Flickable {
                id: editor

                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: width
                contentHeight: editor_column.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                clip: true

                T.ScrollBar.vertical: ScrollBar { }

                ColumnLayout {
                    id: editor_column

                    width: editor.width - Theme.space_3
                    spacing: Theme.space_2

                    Banner {
                        Layout.fillWidth: true
                        Layout.bottomMargin: Theme.space_2
                        visible: !page.roles.manageable
                        text: qsTr("This role is ranked at or above your highest role, so you can't change it.")
                    }

                    SectionLabel {
                        text: qsTr("Role Name")
                    }

                    TextField {
                        Layout.fillWidth: true
                        maximumLength: 100
                        readOnly: !page.roles.can_rename
                        text: page.roles.name
                        onTextEdited: page.roles.name = text
                    }

                    SectionLabel {
                        Layout.topMargin: Theme.space_3
                        text: qsTr("Color")
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: Theme.space_2

                        Swatch {
                            swatch: ""
                            tip: qsTr("No Color")
                        }

                        Repeater {
                            model: page.roles.colors

                            Swatch {
                                required property string modelData

                                swatch: modelData
                                tip: modelData.toUpperCase()
                            }
                        }

                        TextField {
                            width: Theme.control_large * 3
                            height: Theme.control_small
                            enabled: page.roles.manageable
                            placeholderText: qsTr("#hex")
                            text: page.roles.color.toUpperCase()
                            validator: RegularExpressionValidator {
                                regularExpression: /#?[0-9A-Fa-f]{0,6}/
                            }
                            onEditingFinished: {
                                let value = text.trim()

                                if (value === "" || value === "#") {
                                    page.roles.color = ""
                                } else if (value.replace("#", "").length === 6) {
                                    page.roles.color = value.startsWith("#") ? value : "#" + value
                                }
                            }
                        }
                    }

                    Repeater {
                        model: page.roles.groups

                        ColumnLayout {
                            id: group

                            required property var modelData

                            Layout.fillWidth: true
                            Layout.topMargin: Theme.space_4
                            spacing: Theme.space_3

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: Theme.space_1

                                SectionLabel {
                                    text: group.modelData.title
                                }

                                Hint {
                                    visible: text !== ""
                                    text: group.modelData.note
                                }
                            }

                            Repeater {
                                model: group.modelData.items

                                RowLayout {
                                    id: permission

                                    required property var modelData

                                    Layout.fillWidth: true
                                    spacing: Theme.space_4

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 0

                                        Label {
                                            Layout.fillWidth: true
                                            text: permission.modelData.name
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            text: permission.modelData.description
                                            size: "small"
                                            quiet: true
                                            wrapMode: Text.Wrap
                                            elide: Text.ElideNone
                                        }
                                    }

                                    Switch {
                                        checked: permission.modelData.checked
                                        enabled: permission.modelData.enabled
                                        onToggled: page.roles.set_permission(permission.modelData.index, checked)
                                    }
                                }
                            }
                        }
                    }
                }
            }

            EditFooter {
                Layout.fillWidth: true
                section: page.roles
                dirty: page.roles.dirty
                onReset: page.roles.reset()
                onSave: page.roles.apply()
            }
        }
    }

    // One color to give the role, ringed while it is the chosen one; "" is no color.
    component Swatch: T.AbstractButton {
        id: swatch_button

        property string swatch
        property string tip

        readonly property bool chosen: page.roles.color.toLowerCase() === swatch.toLowerCase()

        implicitWidth: Theme.control_small
        implicitHeight: Theme.control_small
        enabled: page.roles.manageable
        hoverEnabled: true
        focusPolicy: Qt.TabFocus
        opacity: enabled ? 1 : Theme.unavailable_opacity
        onClicked: page.roles.color = swatch

        background: Rectangle {
            radius: width / 2
            color: swatch_button.swatch !== "" ? swatch_button.swatch : "transparent"
            border.width: swatch_button.swatch !== "" ? 0 : Theme.border_width
            border.color: Theme.border_strong

            Tint {
                radius: parent.radius
                hovered: swatch_button.hovered
                pressed: swatch_button.down
            }

            Rectangle {
                anchors.fill: parent
                anchors.margins: -Theme.focus_width - Theme.border_width
                radius: width / 2
                color: "transparent"
                visible: swatch_button.chosen
                border.width: Theme.focus_width
                border.color: Theme.accent
            }

            Icon {
                anchors.centerIn: parent
                visible: swatch_button.swatch === ""
                name: "x"
                size: Theme.icon_small
                color: Theme.text_quiet
            }

            FocusRing {
                visible: swatch_button.visualFocus
                control_radius: parent.radius
            }
        }

        ToolTip {
            text: swatch_button.tip
            visible: swatch_button.hovered
        }
    }

    ConfirmDialog {
        id: discard_dialog

        title: qsTr("Unsaved Changes")
        message: qsTr("Discard the changes to %1?").arg(page.roles.role_name)
        confirm_text: qsTr("Discard")
        onConfirmed: page.roles.select(page.pending_role)
    }

    ConfirmDialog {
        id: delete_dialog

        title: qsTr("Delete Role")
        message: qsTr("Delete the role %1? Members who have it lose it.").arg(page.roles.role_name)
        confirm_text: qsTr("Delete Role")
        onConfirmed: page.roles.remove()
    }

    Dialog {
        id: create_dialog

        readonly property bool ready: new_name.text.trim() !== ""

        function create() {
            if (ready) {
                page.roles.create(new_name.text)
                close()
            }
        }

        width: Theme.dialog_width
        title: qsTr("New Role")

        onAboutToShow: new_name.clear()
        onOpened: new_name.forceActiveFocus(Qt.TabFocusReason)

        contentItem: ColumnLayout {
            spacing: Theme.space_2

            SectionLabel {
                text: qsTr("Role Name")
            }

            TextField {
                id: new_name

                Layout.fillWidth: true
                maximumLength: 100
                onAccepted: create_dialog.create()
            }

            Hint {
                text: qsTr("New roles start just above @everyone.")
            }
        }

        footer: DialogButtons {
            Button {
                text: qsTr("Cancel")
                onActivated: create_dialog.close()
            }

            Button {
                text: qsTr("Create Role")
                variant: "primary"
                available: create_dialog.ready
                tip: available ? "" : qsTr("Give the role a name.")
                onActivated: create_dialog.create()
            }
        }
    }
}
