// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// The signed-in client: the guild rail; the guild's title, its channels and the account; the tabs
// over the open tab; and the member list or the search results at the right. The columns are
// resized by the lines between them.
Rectangle {
    id: view

    required property ClientPage page

    readonly property int channels_minimum: 160
    readonly property int messages_minimum: 240
    readonly property int members_minimum: 150
    readonly property int search_minimum: 240

    // The member list or the search results, whichever is shown.
    readonly property int side_minimum: page.search.shown ? search_minimum : page.member_list_shown ? members_minimum : 0

    // Under the tab header, which needs room for its buttons, search and one tab.
    readonly property int content_minimum: Math.max(messages_minimum + side_minimum + Theme.border_width, header.implicitWidth)

    // Every column at its narrowest, with the lines between them.
    readonly property int minimum_width: rail.width + 2 * Theme.border_width + channels_minimum + content_minimum

    // The header, the tabs, the composer and a few lines of messages.
    readonly property int minimum_height: 400

    color: Theme.surface_side

    Shortcut {
        sequence: "Ctrl+Tab"
        onActivated: view.page.step_tab(1)
    }

    Shortcut {
        sequences: ["Ctrl+Shift+Tab", "Ctrl+Shift+Backtab"]
        onActivated: view.page.step_tab(-1)
    }

    Shortcut {
        sequence: "Alt+Left"
        onActivated: view.page.go_back()
    }

    Shortcut {
        sequence: "Alt+Right"
        onActivated: view.page.go_forward()
    }

    Instantiator {
        model: 9

        delegate: Shortcut {
            required property int index

            sequence: "Ctrl+" + (index + 1)
            onActivated: view.page.select_tab_number(index + 1)
        }
    }

    GuildRail {
        id: rail

        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: Theme.control_large + 3 * Theme.space_2
        guilds: view.page.guilds
    }

    Rectangle {
        id: rail_line

        anchors.left: rail.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: Theme.border_width
        color: Theme.border
    }

    SplitView {
        anchors.left: rail_line.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom

        ColumnLayout {
            SplitView.preferredWidth: 220
            SplitView.minimumWidth: view.channels_minimum
            spacing: 0

            GuildTitleBar {
                Layout.fillWidth: true
                title: view.page.title
            }

            Divider {
                Layout.fillWidth: true
            }

            ChannelList {
                Layout.fillWidth: true
                Layout.fillHeight: true
                list: view.page.channels
            }

            AccountBar {
                Layout.fillWidth: true
                panel: view.page.account
            }
        }

        ColumnLayout {
            SplitView.fillWidth: true
            SplitView.minimumWidth: view.content_minimum
            spacing: 0

            TabHeader {
                id: header

                Layout.fillWidth: true
                strip: view.page.strip
            }

            Divider {
                Layout.fillWidth: true
            }

            SplitView {
                Layout.fillWidth: true
                Layout.fillHeight: true

                Item {
                    SplitView.fillWidth: true
                    SplitView.minimumWidth: view.messages_minimum

                    Repeater {
                        model: view.page.strip.rows

                        delegate: ChannelPane {
                            anchors.fill: parent
                            visible: tab === view.page.current
                        }
                    }
                }

                MemberList {
                    SplitView.preferredWidth: 200
                    SplitView.minimumWidth: view.members_minimum
                    visible: view.page.member_list_shown && !view.page.search.shown
                    list: view.page.members
                }

                Rectangle {
                    SplitView.preferredWidth: 340
                    SplitView.minimumWidth: view.search_minimum
                    visible: view.page.search.shown
                    color: Theme.surface_side

                    FoundView {
                        anchors.fill: parent
                        list: view.page.search.list
                        panel: view.page.search.panel
                    }
                }
            }
        }
    }

    // The channel's pins, under the header's pin button.
    T.Popup {
        id: pins

        readonly property point corner: view.mapFromItem(null, view.page.pins.corner)

        x: Math.max(0, corner.x - width)
        y: corner.y + Theme.space_1
        width: Theme.panel_width
        height: Math.max(Theme.preview_height, Math.min(Theme.panel_height, view.height - y - Theme.space_6))
        padding: 0
        focus: true

        onClosed: view.page.pins.shown = false

        contentItem: FoundView {
            focus: true
            list: view.page.pins.list
            panel: view.page.pins.panel
        }

        Connections {
            target: view.page.pins

            function onShown_changed() {
                if (view.page.pins.shown)
                    pins.open();
                else
                    pins.close();
            }
        }
    }

    // The emoji panel, for the composer or a reaction, kept inside the view.
    T.Popup {
        id: emoji

        readonly property point corner: view.mapFromItem(null, view.page.emoji.corner)

        x: Math.max(0, Math.min(view.width - width, view.page.emoji.from_right ? corner.x - width : corner.x))
        y: Math.max(0, Math.min(view.height - height, corner.y - height))
        implicitWidth: implicitContentWidth
        implicitHeight: implicitContentHeight
        padding: 0
        focus: true

        onOpened: view.page.emoji.chooser.opened()
        onClosed: view.page.emoji.shown = false

        contentItem: EmojiPanel {
            focus: true
            chooser: view.page.emoji.chooser
        }

        Connections {
            target: view.page.emoji

            function onShown_changed() {
                if (view.page.emoji.shown)
                    emoji.open();
                else
                    emoji.close();
            }
        }
    }

    // A member's profile card beside where they were clicked, kept inside the view.
    Instantiator {
        model: view.page.card ? [view.page.card] : []

        delegate: T.Popup {
            id: card

            required property ProfileView modelData
            readonly property point anchor: view.mapFromItem(null, view.page.card_anchor)

            parent: view
            x: Math.max(0, Math.min(view.width - width, view.page.card_left ? anchor.x - width - Theme.space_2 : anchor.x + Theme.space_2))
            y: Math.max(0, Math.min(view.height - height, anchor.y))
            implicitWidth: implicitContentWidth
            implicitHeight: implicitContentHeight
            padding: 0
            focus: true

            Component.onCompleted: open()
            onClosed: view.page.close_card()

            contentItem: Profile {
                focus: true
                profile: card.modelData
            }
        }
    }

    // A picture over the whole view; the focus goes back where it was once it closes.
    Loader {
        id: overlay

        readonly property PictureView picture: view.page.current ? view.page.current.picture : null
        property Item returns_to

        anchors.fill: parent
        active: picture !== null

        sourceComponent: ImageViewer {
            view: overlay.picture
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
}
