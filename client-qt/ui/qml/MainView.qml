// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// The application window: the menu bar, when shown; the login page or the client; and a status
// line with the last notice.
Rectangle {
    id: root

    required property MainWindow app

    readonly property bool signed_in: app.page === "client"

    color: Theme.surface_side

    // Opens the menu whose title has `letter` after its "&"; false when none has.
    function open_menu(letter: string): bool {
        for (let index = 0; index < bar.count; ++index) {
            const item = bar.itemAt(index) as T.MenuBarItem;
            const title = item && item.menu ? item.menu.title.toLowerCase() : "";

            if (title.indexOf("&" + letter) >= 0) {
                Qt.callLater(() => item.triggered());
                return true;
            }
        }

        return false;
    }

    // A menu shown by Alt goes again once no menu is open.
    function menu_closed() {
        Qt.callLater(() => {
            for (let index = 0; index < bar.count; ++index) {
                const item = bar.itemAt(index) as T.MenuBarItem;

                if (item && item.menu && item.menu.opened)
                    return;
            }

            root.app.hide_menu_bar_unless_kept();
        });
    }

    // The menus' commands, with keys that work while the menu bar is hidden.
    T.Action {
        id: join_action

        property var keys: "Ctrl+J"

        text: qsTr("&Join Guild…")
        enabled: root.signed_in
        onTriggered: root.app.join_guild()
    }

    T.Action {
        id: new_tab_action

        property var keys: "Ctrl+T"

        text: qsTr("New &Tab")
        enabled: root.signed_in
        onTriggered: root.app.client.new_tab()
    }

    T.Action {
        id: close_tab_action

        property var keys: "Ctrl+W"

        text: qsTr("&Close Tab")
        enabled: root.signed_in
        onTriggered: root.app.client.close_current_tab()
    }

    T.Action {
        id: settings_action

        property var keys: "Ctrl+,"

        text: qsTr("&Settings…")
        enabled: root.signed_in
        onTriggered: root.app.open_settings()
    }

    T.Action {
        id: sign_out_action

        text: qsTr("&Log Out…")
        enabled: root.signed_in
        onTriggered: sign_out_dialog.open()
    }

    T.Action {
        id: quit_action

        property var keys: StandardKey.Quit

        text: qsTr("&Quit")
        onTriggered: root.app.quit()
    }

    T.Action {
        id: member_list_action

        property var keys: "Ctrl+U"

        text: qsTr("&Member List")
        checkable: true
        checked: root.app.member_list
        onTriggered: root.app.member_list = checked
    }

    T.Action {
        id: debug_action

        property var keys: "F12"

        text: qsTr("&Debug Console")
        onTriggered: root.app.toggle_debug()
    }

    T.Action {
        id: refresh_action

        property var keys: StandardKey.Refresh

        text: qsTr("&Refresh")
        enabled: root.signed_in && root.app.has_guild
        onTriggered: root.app.refresh_guild()
    }

    Shortcut {
        sequence: join_action.keys
        enabled: join_action.enabled
        onActivated: join_action.trigger()
    }

    Shortcut {
        sequence: new_tab_action.keys
        enabled: new_tab_action.enabled
        onActivated: new_tab_action.trigger()
    }

    Shortcut {
        sequence: close_tab_action.keys
        enabled: close_tab_action.enabled
        onActivated: close_tab_action.trigger()
    }

    Shortcut {
        sequence: settings_action.keys
        enabled: settings_action.enabled
        onActivated: settings_action.trigger()
    }

    Shortcut {
        sequences: [quit_action.keys]
        enabled: quit_action.enabled
        onActivated: quit_action.trigger()
    }

    Shortcut {
        sequence: member_list_action.keys
        enabled: member_list_action.enabled
        onActivated: member_list_action.trigger()
    }

    Shortcut {
        sequence: debug_action.keys
        enabled: debug_action.enabled
        onActivated: debug_action.trigger()
    }

    Shortcut {
        sequences: [refresh_action.keys]
        enabled: refresh_action.enabled
        onActivated: refresh_action.trigger()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        MenuBar {
            id: bar

            Layout.fillWidth: true
            visible: root.app.menu_bar_shown

            Menu {
                title: qsTr("&File")
                onClosed: root.menu_closed()

                MenuItem { action: join_action; keys: root.app.keys(join_action.keys) }
                MenuSeparator { }
                MenuItem { action: new_tab_action; keys: root.app.keys(new_tab_action.keys) }
                MenuItem { action: close_tab_action; keys: root.app.keys(close_tab_action.keys) }
                MenuSeparator { }
                MenuItem { action: settings_action; keys: root.app.keys(settings_action.keys) }
                MenuItem { action: sign_out_action }
                MenuSeparator { }
                MenuItem { action: quit_action; keys: root.app.keys(quit_action.keys) }
            }

            Menu {
                title: qsTr("&View")
                onClosed: root.menu_closed()

                MenuItem { action: member_list_action; keys: root.app.keys(member_list_action.keys) }

                MenuItem {
                    text: qsTr("Menu &Bar")
                    checkable: true
                    checked: root.app.menu_bar_kept
                    onTriggered: root.app.menu_bar_kept = checked
                }

                Menu {
                    title: qsTr("&Theme")

                    Repeater {
                        model: [
                            { name: "system", text: qsTr("&System") },
                            { name: "light", text: qsTr("&Light") },
                            { name: "dark", text: qsTr("&Dark") },
                        ]

                        delegate: MenuItem {
                            required property var modelData

                            text: modelData.text
                            checkable: true
                            checked: root.app.theme === modelData.name
                            onTriggered: root.app.theme = modelData.name
                        }
                    }
                }

                MenuSeparator { }
                MenuItem { action: debug_action; keys: root.app.keys(debug_action.keys) }
            }

            Menu {
                title: qsTr("&Guild")
                onClosed: root.menu_closed()

                MenuItem { action: refresh_action; keys: root.app.keys(refresh_action.keys) }

                MenuItem {
                    text: qsTr("Guild &Settings…")
                    enabled: root.signed_in && root.app.has_guild
                    onTriggered: root.app.open_current_guild_settings()
                }

                MenuItem {
                    text: qsTr("&Leave Guild…")
                    enabled: root.signed_in && root.app.has_guild
                    visible: !root.app.owns_guild
                    onTriggered: root.app.leave_current_guild()
                }
            }

            Menu {
                title: qsTr("&Help")
                onClosed: root.menu_closed()

                MenuItem {
                    text: qsTr("&About Binguschat")
                    onTriggered: about_dialog.open()
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            // A press below a menu bar shown by Alt puts it away.
            PointHandler {
                onActiveChanged: {
                    if (active)
                        root.app.hide_menu_bar_unless_kept();
                }
            }

            FocusScope {
                anchors.fill: parent
                visible: root.app.page === "login"
                focus: visible

                LoginPage {
                    anchors.fill: parent
                    focus: true
                    form: root.app.login
                }
            }

            FocusScope {
                anchors.fill: parent
                visible: root.signed_in
                focus: visible

                ClientView {
                    anchors.fill: parent
                    focus: true
                    page: root.app.client
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: status_text.implicitHeight + 2 * Theme.space_1
            color: Theme.surface_side

            Divider {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
            }

            Label {
                id: status_text

                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: Theme.space_2
                anchors.rightMargin: Theme.space_2
                size: "small"
                quiet: true
                text: root.app.status
            }
        }
    }

    Connections {
        target: root.app

        function onLeave_asked(origin: string, name: string) {
            leave_dialog.origin = origin;
            leave_dialog.message = qsTr("Leave %1? You will need to join again, and an invite if the guild requires one.").arg(name);
            leave_dialog.open();
        }
    }

    ConfirmDialog {
        id: leave_dialog

        property string origin

        title: qsTr("Leave Guild")
        confirm_text: qsTr("Leave")
        onConfirmed: root.app.leave(origin)
    }

    ConfirmDialog {
        id: sign_out_dialog

        title: qsTr("Log Out")
        message: root.app.sign_out_question
        confirm_text: qsTr("Log Out")
        onConfirmed: root.app.sign_out()
    }

    Dialog {
        id: about_dialog

        title: qsTr("About Binguschat")
        width: Theme.dialog_width
        onOpened: ok.forceActiveFocus(Qt.TabFocusReason)

        contentItem: Label {
            text: qsTr("Binguschat %1\nA federated chat client.").arg(root.app.version)
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        footer: DialogButtons {
            Button {
                id: ok

                text: qsTr("OK")
                variant: "primary"
                onActivated: about_dialog.close()
            }
        }
    }
}
