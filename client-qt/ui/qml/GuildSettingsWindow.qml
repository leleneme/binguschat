// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Binguschat
import Binguschat.Design

// A section the user lacks the permission for stays listed, faded, and its tip names the permission.
Rectangle {
    id: window

    required property GuildSettings guild

    color: Theme.surface
    focus: true

    Keys.onEscapePressed: window.guild.close()

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: Theme.control_large * 6
            color: Theme.surface_side

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.margins: Theme.space_4
                    spacing: 0

                    Label {
                        Layout.fillWidth: true
                        text: window.guild.name
                        size: "heading"
                        strong: true
                    }

                    Label {
                        Layout.fillWidth: true
                        text: window.guild.origin
                        size: "small"
                        quiet: true
                    }
                }

                Divider {
                    Layout.fillWidth: true
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.margins: Theme.space_2
                    spacing: Theme.space_1

                    SectionLabel {
                        Layout.margins: Theme.space_2
                        text: qsTrId("guild_settings.guild")
                    }

                    SectionRow {
                        page: GuildSettings.Page.OVERVIEW
                    }

                    SectionRow {
                        page: GuildSettings.Page.CHANNELS
                    }

                    SectionRow {
                        page: GuildSettings.Page.EMOJIS
                    }

                    SectionRow {
                        page: GuildSettings.Page.ROLES
                    }

                    SectionLabel {
                        Layout.margins: Theme.space_2
                        Layout.topMargin: Theme.space_3
                        text: qsTrId("guild_settings.people")
                    }

                    SectionRow {
                        page: GuildSettings.Page.MEMBERS
                    }

                    SectionRow {
                        page: GuildSettings.Page.INVITES
                    }

                    SectionRow {
                        page: GuildSettings.Page.BANS
                    }

                    SectionLabel {
                        Layout.margins: Theme.space_2
                        Layout.topMargin: Theme.space_3
                        text: qsTrId("guild_settings.moderation")
                    }

                    SectionRow {
                        page: GuildSettings.Page.AUDIT
                    }
                }

                Item {
                    Layout.fillHeight: true
                }
            }
        }

        Divider {
            vertical: true
            Layout.fillHeight: true
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: window.guild.page

            GuildOverviewPage {
                overview: window.guild.overview
            }

            GuildChannelsPage {
                channels: window.guild.channels
            }

            GuildEmojisPage {
                emojis: window.guild.emojis
            }

            GuildRolesPage {
                roles: window.guild.roles
            }

            GuildMembersPage {
                members: window.guild.members
            }

            GuildInvitesPage {
                invites: window.guild.invites
            }

            GuildBansPage {
                bans: window.guild.bans
            }

            GuildAuditPage {
                audit: window.guild.audit
            }
        }
    }

    component SectionRow: ListRow {
        id: row

        required property int page

        readonly property var section: window.guild.sections[page]

        Layout.fillWidth: true
        text: section.name
        selected: window.guild.page === page
        opacity: section.allowed ? 1 : Theme.unavailable_opacity
        onClicked: {
            if (section.allowed) {
                window.guild.page = page
            }
        }

        Loader {
            active: row.hovered && !row.section.allowed

            sourceComponent: ToolTip {
                parent: row
                visible: true
                text: row.section.tip
            }
        }
    }
}
