// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import Binguschat.Design

// Every token and component of Binguschat.Design, in each of its states.
Rectangle {
    id: gallery_root

    // set_dark(bool) and avatar(name, key), from design_gallery.cpp.
    required property var gallery
    required property bool dark

    // The height that shows every section at once, for screenshots.
    readonly property int full_height: bar.height + page.contentHeight

    color: Theme.surface

    component Section: Column {
        id: section

        property string title
        default property alias items: body.data

        width: parent ? parent.width : 0
        spacing: Theme.space_3

        Label {
            text: section.title
            size: "heading"
            strong: true
        }

        Flow {
            id: body

            width: parent.width
            spacing: Theme.space_4
        }
    }

    component Caption: Label {
        size: "small"
        quiet: true
    }

    component Swatch: Column {
        id: swatch

        property string name
        property color value

        spacing: Theme.space_1

        Rectangle {
            width: 120
            height: 48
            radius: Theme.radius_small
            color: swatch.value
            border.width: Theme.border_width
            border.color: Theme.border
        }

        Caption {
            text: swatch.name
        }
    }

    component Sample: Column {
        id: sample

        property string caption
        default property alias content: holder.data

        spacing: Theme.space_2

        Item {
            id: holder

            width: childrenRect.width
            height: childrenRect.height
        }

        Caption {
            text: sample.caption
        }
    }

    Rectangle {
        id: bar

        width: parent.width
        height: Theme.control_large + Theme.space_4
        color: Theme.surface_side

        Label {
            anchors.verticalCenter: parent.verticalCenter
            x: Theme.space_5
            text: "Binguschat.Design"
            size: "heading"
            strong: true
        }

        Switch {
            anchors.verticalCenter: parent.verticalCenter
            anchors.right: parent.right
            anchors.rightMargin: Theme.space_5
            text: "Dark"
            checked: gallery_root.dark
            onToggled: gallery_root.gallery.set_dark(checked)
        }

        Divider {
            anchors.bottom: parent.bottom
            width: parent.width
        }
    }

    Flickable {
        id: page

        anchors.fill: parent
        anchors.topMargin: bar.height
        contentHeight: sections.height + Theme.space_6 * 2
        clip: true

        ScrollBar.vertical: ScrollBar { }

        Column {
            id: sections

            x: Theme.space_5
            y: Theme.space_5
            width: page.width - Theme.space_5 * 2
            spacing: Theme.space_6

            Section {
                title: "Colors"

                Swatch { name: "surface"; value: Theme.surface }
                Swatch { name: "surface_side"; value: Theme.surface_side }
                Swatch { name: "surface_raised"; value: Theme.surface_raised }
                Swatch { name: "field"; value: Theme.field }
                Swatch { name: "text"; value: Theme.text }
                Swatch { name: "text_quiet"; value: Theme.text_quiet }
                Swatch { name: "accent"; value: Theme.accent }
                Swatch { name: "chosen"; value: Theme.chosen }
                Swatch { name: "danger"; value: Theme.danger }
                Swatch { name: "alert"; value: Theme.alert }
                Swatch { name: "speaking"; value: Theme.speaking }
                Swatch { name: "tile"; value: Theme.tile }
            }

            Section {
                title: "Text"

                Column {
                    spacing: Theme.space_2

                    Label { text: "Title, 20: the channel's name"; size: "title"; strong: true }
                    Label { text: "Heading, 16: a dialog's or a section's title"; size: "heading"; strong: true }
                    Label { text: "Body, 14: messages, labels and buttons" }
                    Label { text: "Body, quiet: what supports the main text"; quiet: true }
                    Label { text: "Small, 12: names over video, captions, counts"; size: "small" }
                    SectionLabel { text: "Section label: a small heading over a group" }
                }
            }

            Section {
                title: "Buttons"

                Sample { caption: "primary"; Button { text: "Join Voice"; variant: "primary" } }
                Sample { caption: "secondary"; Button { text: "Cancel" } }
                Sample { caption: "quiet"; Button { text: "Not now"; variant: "quiet" } }
                Sample { caption: "danger"; Button { text: "Delete Channel"; variant: "danger" } }
                Sample { caption: "with an icon"; Button { text: "Invite"; icon_name: "plus" } }
                Sample { caption: "small"; Button { text: "Retry"; size: "small" } }
                Sample { caption: "large"; Button { text: "Join Voice"; variant: "primary"; size: "large" } }
                Sample { caption: "not available, with a reason"; Button { text: "Share Screen"; available: false; tip: "You cannot share your screen in this channel" } }
            }

            Section {
                title: "Icon buttons"

                Sample { caption: "plain"; IconButton { icon_name: "mic"; tip: "Mute" } }
                Sample { caption: "selected"; IconButton { icon_name: "video"; selected: true; tip: "Turn Off Camera" } }
                Sample { caption: "alert"; IconButton { icon_name: "mic-off"; variant: "alert"; tip: "Unmute" } }
                Sample { caption: "danger, wide"; IconButton { icon_name: "phone-off"; variant: "danger"; size: "large"; implicitWidth: Theme.control_large + Theme.space_4; tip: "Disconnect" } }
                Sample { caption: "small"; IconButton { icon_name: "settings"; size: "small"; tip: "Settings" } }
                Sample { caption: "not available"; IconButton { icon_name: "monitor"; available: false; tip: "You cannot share your screen in this channel" } }

                Sample {
                    caption: "overlay, over video"

                    Rectangle {
                        width: overlay_row.width + Theme.space_4
                        height: overlay_row.height + Theme.space_4
                        radius: Theme.radius_small
                        color: "#3a5a7a"

                        Rectangle {
                            anchors.centerIn: parent
                            width: overlay_row.width + Theme.space_2
                            height: overlay_row.height + Theme.space_1
                            radius: Theme.radius_small
                            color: Theme.scrim

                            Row {
                                id: overlay_row

                                anchors.centerIn: parent
                                spacing: 2

                                IconButton { icon_name: "volume-2"; variant: "overlay"; size: "small"; tip: "Mute" }
                                Slider { anchors.verticalCenter: parent.verticalCenter; ink: Theme.on_scrim; value: 0.6 }
                                IconButton { icon_name: "maximize"; variant: "overlay"; size: "small"; tip: "Full Screen" }
                            }
                        }
                    }
                }
            }

            Section {
                title: "Fields and choices"

                Sample { caption: "text field"; TextField { placeholderText: "Message #general" } }
                Sample { caption: "invalid"; TextField { text: "lena@"; invalid: true } }
                Sample { caption: "text area"; TextArea { width: 240; placeholderText: "About me" } }
                Sample { caption: "combo box"; ComboBox { model: ["System", "Light", "Dark"] } }
                Sample { caption: "segmented control"; SegmentedControl { model: ["720p", "1080p", "1440p", "Source"]; current_index: 1 } }

                Sample {
                    caption: "check boxes"

                    Column {
                        spacing: Theme.space_2
                        CheckBox { text: "Noise suppression"; checked: true }
                        CheckBox { text: "Echo cancellation" }
                        CheckBox { text: "Not available"; enabled: false }
                    }
                }

                Sample {
                    caption: "radio buttons"

                    Column {
                        spacing: Theme.space_2
                        RadioButton { text: "All messages"; checked: true }
                        RadioButton { text: "Only mentions" }
                        RadioButton { text: "Nothing" }
                    }
                }

                Sample {
                    caption: "switches"

                    Column {
                        spacing: Theme.space_2
                        Switch { text: "Show my camera to myself"; checked: true }
                        Switch { text: "Start muted" }
                    }
                }

                Sample { caption: "slider"; Slider { width: 200; value: 0.4 } }

                Sample {
                    caption: "level slider: the level below and above the value"

                    LevelSlider {
                        width: 240
                        from: -100
                        to: 0
                        value: -50
                        level: -30
                        value_text: "-50 dB"
                    }
                }

                Sample {
                    caption: "level slider, automatic: quiet, then open"

                    Column {
                        spacing: Theme.space_2

                        LevelSlider { width: 240; from: -100; to: 0; level: -70; automatic: true }
                        LevelSlider { width: 240; from: -100; to: 0; level: -30; open: true; automatic: true }
                    }
                }
            }

            Section {
                title: "Lists and people"

                Sample {
                    caption: "rows: selected, new, mentions, read"

                    Rectangle {
                        width: 240
                        height: rows.height + Theme.space_2 * 2
                        radius: Theme.radius_small
                        color: Theme.surface_side

                        Column {
                            id: rows

                            x: Theme.space_2
                            y: Theme.space_2
                            width: parent.width - Theme.space_2 * 2

                            ListRow { width: parent.width; text: "general"; icon_name: "feather"; selected: true }
                            ListRow { width: parent.width; text: "announcements"; icon_name: "flag"; strong: true }
                            ListRow { width: parent.width; text: "random"; icon_name: "smile"; strong: true; count: 3 }
                            ListRow { width: parent.width; text: "music"; icon_name: "headphones" }
                            ListRow { width: parent.width; text: "Lounge"; icon_name: "volume-2" }
                            ListRow { width: parent.width; text: "Log Out"; danger: true }
                        }
                    }
                }

                Sample {
                    caption: "table, one row chosen and one strong"

                    Table {
                        width: 420
                        visible_rows: 3
                        columns: [
                            { title: "Device", role: "name", weight: 2 },
                            { title: "Signed In", role: "signed_in", weight: 2 },
                            { title: "Expires", role: "expires", weight: 2 }
                        ]
                        rows: [
                            { name: "This device", signed_in: "05/12/2026", expires: "04/01/2027", current: true },
                            { name: "Device 3f9c41a0", signed_in: "29/11/2026", expires: "29/12/2026", current: false }
                        ]
                        strong_role: "current"
                        current_index: 1
                    }
                }

                Sample {
                    caption: "avatars and presence"

                    Row {
                        spacing: Theme.space_3

                        Avatar { source: gallery_root.gallery.avatar("Lena", "lena"); size: 40; presence: "online" }
                        Avatar { source: gallery_root.gallery.avatar("João", "joao"); size: 40; presence: "idle" }
                        Avatar { source: gallery_root.gallery.avatar("Emily", "emily"); size: 40; presence: "busy" }
                        Avatar { source: gallery_root.gallery.avatar("Marcos", "marcos"); size: 40; presence: "offline" }
                        Avatar { source: gallery_root.gallery.avatar("Rômulo", "romulo"); size: 24 }
                    }
                }

                Sample {
                    caption: "badges"

                    Row {
                        spacing: Theme.space_2
                        Badge { count: 1 }
                        Badge { count: 12 }
                        Badge { count: 250 }
                    }
                }
            }

            Section {
                title: "Navigation"

                Sample {
                    caption: "tab bar"

                    TabBar {
                        width: 320

                        TabButton { text: "Emoji" }
                        TabButton { text: "GIFs" }
                        TabButton { text: "Stickers" }
                    }
                }
            }

            Section {
                title: "Feedback"

                Sample { caption: "banner"; Banner { width: 420; text: "Henrique invited you to Night Owls." } }
                Sample { caption: "alert, with its fix"; Banner { width: 420; kind: "alert"; text: "Could not reach the guild."; action_text: "Retry" } }
                Sample { caption: "spinner"; Spinner { } }

                Sample {
                    caption: "tooltip"

                    Item {
                        width: 200
                        height: 64

                        IconButton {
                            id: tipped

                            anchors.bottom: parent.bottom
                            anchors.horizontalCenter: parent.horizontalCenter
                            icon_name: "settings"
                        }

                        ToolTip {
                            parent: tipped
                            visible: true
                            delay: 0
                            text: "Settings"
                        }
                    }
                }
            }

            Section {
                title: "Surfaces"

                Sample {
                    caption: "card"

                    Card {
                        width: 300

                        Column {
                            width: parent.width
                            spacing: Theme.space_2

                            Label { text: "Night Owls"; size: "heading"; strong: true }
                            Label { width: parent.width; text: "A guild for people who stay up late."; quiet: true; wrapMode: Text.Wrap }
                        }
                    }
                }

                Sample {
                    caption: "menu"

                    Button {
                        text: "Open Menu"
                        onActivated: menu.popup()

                        Menu {
                            id: menu

                            MenuItem { text: "Reply"; icon_name: "corner-up-left" }
                            MenuItem { text: "Pin Message"; icon_name: "flag" }
                            MenuItem { text: "Notify Me"; checkable: true; checked: true }
                            MenuSeparator { }
                            MenuItem { text: "Delete Message"; icon_name: "trash-2"; destructive: true }
                        }
                    }
                }

                Sample {
                    caption: "dialog"

                    Button {
                        text: "Open Dialog"
                        onActivated: dialog.open()
                    }
                }

                Sample {
                    caption: "divider"

                    Divider { width: 200 }
                }
            }
        }
    }

    Dialog {
        id: dialog

        title: "Leave Night Owls?"
        width: 400

        Label {
            width: parent.width
            text: "You will need a new invite to join again."
            wrapMode: Text.Wrap
        }

        footer: DialogButtons {
            Button { text: "Cancel"; onActivated: dialog.close() }
            Button { text: "Leave Guild"; variant: "danger"; onActivated: dialog.close() }
        }
    }
}
