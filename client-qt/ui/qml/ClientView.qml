// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// The signed-in client: the guild rail; the guild's title, its channels and the account; the tabs
// over the open tab; and the member list or the search results at the right. The columns are
// resized by the lines between them.
Rectangle {
    id: view

    required property ClientPage page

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
            SplitView.minimumWidth: 160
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
            SplitView.minimumWidth: 240
            spacing: 0

            TabHeader {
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
                    SplitView.minimumWidth: 240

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
                    SplitView.minimumWidth: 150
                    visible: view.page.member_list_shown && !view.page.search.shown
                    list: view.page.members
                }

                Rectangle {
                    SplitView.preferredWidth: 340
                    SplitView.minimumWidth: 240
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
