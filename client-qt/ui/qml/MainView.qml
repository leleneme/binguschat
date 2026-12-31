// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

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

        text: qsTrId("menu.join_guild")
        enabled: root.signed_in
        onTriggered: root.app.join_guild()
    }

    T.Action {
        id: new_tab_action

        property var keys: "Ctrl+T"

        text: qsTrId("menu.new_tab")
        enabled: root.signed_in
        onTriggered: root.app.client.new_tab()
    }

    T.Action {
        id: close_tab_action

        property var keys: "Ctrl+W"

        text: qsTrId("menu.close_tab")
        enabled: root.signed_in
        onTriggered: root.app.client.close_current_tab()
    }

    T.Action {
        id: settings_action

        property var keys: "Ctrl+,"

        text: qsTrId("menu.settings")
        enabled: root.signed_in
        onTriggered: root.app.open_settings()
    }

    T.Action {
        id: sign_out_action

        text: qsTrId("menu.log_out")
        enabled: root.signed_in
        onTriggered: sign_out_dialog.open()
    }

    T.Action {
        id: quit_action

        property var keys: StandardKey.Quit

        text: qsTrId("menu.quit")
        onTriggered: root.app.quit()
    }

    T.Action {
        id: member_list_action

        property var keys: "Ctrl+U"

        text: qsTrId("menu.member_list")
        checkable: true
        checked: root.app.member_list
        onTriggered: root.app.member_list = checked
    }

    T.Action {
        id: debug_action

        property var keys: "F12"

        text: qsTrId("menu.debug_console")
        onTriggered: root.app.toggle_debug()
    }

    T.Action {
        id: refresh_action

        property var keys: StandardKey.Refresh

        text: qsTrId("menu.refresh")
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
                title: qsTrId("menu.file")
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
                title: qsTrId("menu.view")
                onClosed: root.menu_closed()

                MenuItem { action: member_list_action; keys: root.app.keys(member_list_action.keys) }

                MenuItem {
                    text: qsTrId("menu.menu_bar")
                    checkable: true
                    checked: root.app.menu_bar_kept
                    onTriggered: root.app.menu_bar_kept = checked
                }

                Menu {
                    title: qsTrId("menu.theme")

                    Repeater {
                        model: [
                            { name: "system", text: qsTrId("menu.system") },
                            { name: "light", text: qsTrId("menu.light") },
                            { name: "dark", text: qsTrId("menu.dark") },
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
                title: qsTrId("menu.guild")
                onClosed: root.menu_closed()

                MenuItem { action: refresh_action; keys: root.app.keys(refresh_action.keys) }

                MenuItem {
                    text: qsTrId("menu.guild_settings")
                    enabled: root.signed_in && root.app.has_guild
                    onTriggered: root.app.open_current_guild_settings()
                }

                MenuItem {
                    text: qsTrId("menu.leave_guild")
                    enabled: root.signed_in && root.app.has_guild
                    visible: !root.app.owns_guild
                    onTriggered: root.app.leave_current_guild()
                }
            }

            Menu {
                title: qsTrId("menu.help")
                onClosed: root.menu_closed()

                MenuItem {
                    text: qsTrId("menu.about_binguschat")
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
                    id: client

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
                anchors.right: grip.left
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: Theme.space_2
                anchors.rightMargin: Theme.space_2
                size: "small"
                quiet: true
                text: root.app.status
            }

            Item {
                id: grip

                anchors.right: parent.right
                anchors.bottom: parent.bottom
                width: Theme.icon_small
                height: Theme.icon_small

                Repeater {
                    model: [[2, 0], [1, 1], [2, 1], [0, 2], [1, 2], [2, 2]]

                    delegate: Rectangle {
                        required property var modelData

                        x: Theme.space_1 * modelData[0] + 2
                        y: Theme.space_1 * modelData[1] + 2
                        width: 2
                        height: 2
                        color: Theme.text_quiet
                    }
                }

                HoverHandler {
                    cursorShape: Qt.SizeFDiagCursor
                }

                DragHandler {
                    target: null
                    onActiveChanged: {
                        if (active)
                            root.Window.window.startSystemResize(Qt.RightEdge | Qt.BottomEdge);
                    }
                }
            }
        }
    }

    // Over the bars too.
    Loader {
        id: video_screen

        property Item returns_to

        anchors.fill: parent
        active: root.signed_in && root.app.client.video.full_screen

        sourceComponent: VideoScreen {
            player: root.app.client.video
        }

        onLoaded: {
            returns_to = Window.activeFocusItem;
            (item as Item).forceActiveFocus();
        }

        onActiveChanged: {
            if (!active && returns_to)
                returns_to.forceActiveFocus();
        }
    }

    // The client's columns at their narrowest, or the login card, with the bars above and below.
    Binding {
        target: root.Window.window
        property: "minimumWidth"
        value: root.signed_in ? client.minimum_width : Theme.dialog_width + 2 * Theme.space_6
        when: root.Window.window !== null
    }

    Binding {
        target: root.Window.window
        property: "minimumHeight"
        value: client.minimum_height + (bar.visible ? bar.implicitHeight : 0) + status_text.implicitHeight + 2 * Theme.space_1
        when: root.Window.window !== null
    }

    Connections {
        target: root.app.popups

        function onMenu_requested(menu: ContextMenu) {
            const shown = context_menu.createObject(root, { source: menu }) as Menu;
            shown.fill(shown, menu.entries);

            const at = root.mapFromGlobal(menu.position.x, menu.position.y);
            shown.popup(root, at.x, at.y);

            // Its height is known only once laid out.
            if (menu.above)
                shown.y = Qt.binding(() => Math.max(0, at.y - shown.height));
        }

        function onQuestion_requested(question: Question) {
            (question_dialog.createObject(root, { question: question }) as ConfirmDialog).open();
        }

        function onFile_requested(request: FileRequest) {
            const dialog = file_dialog.createObject(root, { request: request }) as FileDialog;

            // Only once it saves can a file that does not exist yet be suggested.
            if (request.file.toString() !== "")
                dialog.selectedFile = request.file;

            dialog.open();
        }
    }

    Component {
        id: context_menu

        Menu {
            id: shown

            required property ContextMenu source

            function fill(target: Menu, entries: list<var>) {
                for (const entry of entries) {
                    if (entry.kind === "separator") {
                        target.addItem(separator.createObject(target.contentItem) as MenuSeparator);
                    } else if (entry.kind === "slider") {
                        const slider = menu_slider.createObject(target.contentItem, {
                            text: entry.text,
                            entry_id: entry.id,
                            value: entry.value,
                            to: entry.maximum,
                        }) as MenuSlider;
                        slider.moved.connect(value => {
                            if (shown.source)
                                shown.source.slide(slider.entry_id, value);
                        });
                        target.addItem(slider);
                    } else if (entry.kind === "menu") {
                        const submenu = nested.createObject(target, { title: entry.text }) as Menu;
                        fill(submenu, entry.entries);
                        target.addMenu(submenu);
                    } else {
                        target.addItem(menu_item.createObject(target.contentItem, {
                            text: entry.text,
                            entry_id: entry.id,
                            icon_name: entry.icon,
                            dot: entry.dot,
                            keys: entry.keys,
                            tip: entry.tip,
                            checkable: entry.checkable,
                            checked: entry.checked,
                            enabled: entry.enabled,
                            destructive: entry.destructive,
                        }) as MenuItem);
                    }
                }
            }

            onClosed: {
                if (source)
                    source.close();

                destroy();
            }

            Component {
                id: menu_item

                MenuItem {
                    property int entry_id

                    onTriggered: {
                        if (shown.source)
                            shown.source.choose(entry_id);
                    }
                }
            }

            Component {
                id: menu_slider

                MenuSlider {
                    property int entry_id
                }
            }

            Component {
                id: separator

                MenuSeparator { }
            }

            Component {
                id: nested

                Menu { }
            }
        }
    }

    Component {
        id: file_dialog

        FileDialog {
            id: choosing

            required property FileRequest request

            title: request ? request.title : ""
            parentWindow: request && request.window ? request.window : root.Window.window
            nameFilters: request ? request.filters : []
            currentFolder: request ? request.folder : ""
            fileMode: !request || request.mode === "open" ? FileDialog.OpenFile : request.mode === "open_many" ? FileDialog.OpenFiles : FileDialog.SaveFile

            onAccepted: {
                if (request)
                    request.accept(selectedFiles);

                choosing.destroy();
            }

            onRejected: {
                if (request)
                    request.reject();

                choosing.destroy();
            }
        }
    }

    Component {
        id: question_dialog

        ConfirmDialog {
            id: asking

            required property Question question

            title: question ? question.title : ""
            message: question ? question.text : ""
            confirm_text: question ? question.confirm_text : ""
            destructive: question ? question.destructive : false

            onConfirmed: {
                if (question)
                    question.answer(true);
            }

            onClosed: {
                if (question)
                    question.answer(false);

                asking.destroy();
            }
        }
    }

    Connections {
        target: root.app

        function onLeave_asked(origin: string, name: string) {
            leave_dialog.origin = origin;
            leave_dialog.message = qsTrId("menu.leave_you_need_join").arg(name);
            leave_dialog.open();
        }
    }

    ConfirmDialog {
        id: leave_dialog

        property string origin

        title: qsTrId("menu.leave_guild_title")
        confirm_text: qsTrId("menu.leave")
        onConfirmed: root.app.leave(origin)
    }

    ConfirmDialog {
        id: sign_out_dialog

        title: qsTrId("menu.log_out_confirm")
        message: root.app.sign_out_question
        confirm_text: qsTrId("menu.log_out_confirm")
        onConfirmed: root.app.sign_out()
    }

    Dialog {
        id: about_dialog

        title: qsTrId("menu.about_title")
        width: Theme.dialog_width
        onOpened: ok.forceActiveFocus(Qt.TabFocusReason)

        contentItem: Label {
            text: qsTrId("menu.about_text").arg(root.app.version)
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        footer: DialogButtons {
            Button {
                id: ok

                text: qsTrId("menu.ok")
                variant: "primary"
                onActivated: about_dialog.close()
            }
        }
    }
}
