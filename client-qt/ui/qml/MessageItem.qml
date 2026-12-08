// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Effects
import QtQuick.Window
import Binguschat
import Binguschat.Design

// One row of the message list: a message, an unsent one, a pin entry, or a marker at either end.
// The stage handles the pointer and asks the row what is under it with hit().
Item {
    id: row

    required property MessageList list
    required property MessageStage stage

    required property int index
    required property string key
    required property string kind
    required property string title
    required property string author
    required property var author_color
    required property string avatar
    required property string time
    required property string date
    required property string when
    required property bool group_start
    required property bool day_start
    required property bool deleted
    required property bool failed
    required property string status
    required property bool mentions_me
    required property bool has_text
    required property var version
    required property var reply
    required property var attachments
    required property var reactions
    required property var pieces

    readonly property bool is_message: kind === "message" || kind === "pending"
    readonly property bool hovered: stage.hovered_key === key
    readonly property int text_left: Theme.space_4 + Theme.avatar + Theme.space_3
    readonly property int text_width: list.text_width
    readonly property color name_color: author_color ? author_color : Theme.text

    width: ListView.view ? ListView.view.width : 0
    height: kind === "older" || kind === "newer" ? loading.height
        : kind === "start" ? start.height
        : day.height + body.height

    // What is under `point` (in the row): the author, the replied or pinned message, the channel's
    // pins, a reaction or the add button after them (their count), an attachment, or a link or
    // hidden spoiler in the text.
    function hit(point) {
        let found = { key: row.key, author: false, reply: false, pins: false, reaction: -1, attachment: -1, text: null };

        if (!is_message && kind !== "pin")
            return found;

        found.author = group_start && (within(picture, point) || within(name_label, point));
        found.reply = within(reply_line, point);

        for (let i = 0; i < sentence_pieces.count; ++i) {
            const piece = sentence_pieces.itemAt(i) as SentencePiece;

            if (piece.link !== "" && within(piece, point)) {
                found.author = found.author || piece.link === "author";
                found.reply = found.reply || piece.link === "message";
                found.pins = piece.link === "pins";
            }
        }

        for (let i = 0; i < chips.count; ++i) {
            if (within(chips.itemAt(i), point))
                found.reaction = i;
        }

        if (within(add_reaction, point))
            found.reaction = chips.count;

        for (let i = 0; i < files.count; ++i) {
            if (within(files.itemAt(i), point))
                found.attachment = i;
        }

        if (!deleted && within(formatted, point)) {
            const at = formatted.mapFromItem(row, point.x, point.y);
            const text_hit = list.hit(key, at);

            if (text_hit.url !== undefined && (text_hit.url !== "" || text_hit.spoiler >= 0))
                found.text = text_hit;
        }

        return found;
    }

    function clickable(found) {
        return found.author || found.reply || found.pins || found.reaction >= 0 || found.attachment >= 0;
    }

    // The place in the text at `point` (in the row), or -1; see MessageList.position.
    function text_position(point, clamp, on_character) {
        if (!is_message)
            return clamp ? 0 : -1;

        return list.position(key, formatted.mapFromItem(row, point.x, point.y), clamp, on_character);
    }

    component SentencePiece: Label {
        required property var modelData
        required property FontMetrics metrics
        required property color name_color

        readonly property string link: modelData.link

        leftPadding: modelData.space ? metrics.advanceWidth(" ") : 0
        strong: link !== ""
        quiet: link === ""
        textFormat: Text.StyledText
        color: link === "author" ? name_color : link !== "" ? Theme.text : Theme.text_quiet
        text: Emoji.markup(modelData.text, Theme.text_body)
    }

    function within(item, point) {
        if (!item || !item.visible)
            return false;

        const at = item.mapFromItem(row, point.x, point.y);
        return at.x >= 0 && at.y >= 0 && at.x < item.width && at.y < item.height;
    }

    Item {
        id: loading

        visible: row.kind === "older" || row.kind === "newer"
        width: row.width
        height: visible ? Theme.control_large + Theme.space_4 : 0

        Row {
            anchors.centerIn: parent
            spacing: Theme.space_2

            Spinner {
                anchors.verticalCenter: parent.verticalCenter
                running: loading.visible
            }

            Label {
                anchors.verticalCenter: parent.verticalCenter
                quiet: true
                text: row.kind === "older" ? qsTr("Loading older messages…") : qsTr("Loading newer messages…")
            }
        }
    }

    Column {
        id: start

        visible: row.kind === "start"
        x: Theme.space_4
        width: row.width - Theme.space_4 * 2
        height: visible ? implicitHeight + Theme.space_3 : 0
        topPadding: Theme.space_5
        spacing: Theme.space_1

        Label {
            width: parent.width
            size: "title"
            strong: true
            text: row.title === "" ? qsTr("The beginning of this channel") : qsTr("Welcome to %1").arg("#" + row.title)
        }

        Label {
            width: parent.width
            quiet: true
            wrapMode: Text.Wrap
            text: row.title === "" ? qsTr("There are no older messages.") : qsTr("This is the start of the %1 channel.").arg("#" + row.title)
        }
    }

    // A line with the date where a new day starts.
    Item {
        id: day

        visible: row.day_start && (row.is_message || row.kind === "pin")
        width: row.width
        height: visible ? date_label.implicitHeight + Theme.space_4 : 0

        Divider {
            anchors.verticalCenter: parent.verticalCenter
            x: Theme.space_4
            width: date_label.x - Theme.space_2 - x
        }

        Label {
            id: date_label

            anchors.centerIn: parent
            size: "small"
            strong: true
            quiet: true
            text: row.date
        }

        Divider {
            anchors.verticalCenter: parent.verticalCenter
            x: date_label.x + date_label.width + Theme.space_2
            width: row.width - Theme.space_4 - x
        }
    }

    Item {
        id: body

        visible: row.is_message || row.kind === "pin"
        y: day.height
        width: row.width
        height: visible ? Math.max(column.y + column.height, header.visible ? column.y + header.y + Theme.avatar : 0) + Theme.space_1 : 0

        Rectangle {
            anchors.fill: parent
            visible: row.mentions_me
            color: Theme.mention_tint

            Rectangle {
                width: 2
                height: parent.height
                color: Theme.mention
            }
        }

        Rectangle {
            anchors.fill: parent
            color: Theme.chosen
            visible: row.list.flash_key === row.key || (row.list.current_key === row.key && !row.list.has_selection)
        }

        Rectangle {
            anchors.fill: parent
            color: Theme.text
            opacity: row.hovered ? Theme.quiet_tint : 0
        }

        // The pin in the avatar's column, beside the sentence.
        Icon {
            visible: row.kind === "pin"
            x: Theme.space_4 + (Theme.avatar - size) / 2
            y: column.y + (time_hint.height - size) / 2
            size: Theme.icon_small
            name: "pin"
            color: Theme.text_quiet
        }

        // A continuing message shows its time in the margin when hovered.
        Label {
            id: time_hint

            visible: row.is_message && !row.group_start && row.hovered
            x: Theme.space_1
            y: column.y
            width: row.text_left - Theme.space_2 - x
            horizontalAlignment: Text.AlignRight
            size: "small"
            quiet: true
            text: row.time
        }

        Column {
            id: column

            x: row.text_left
            y: row.group_start || row.kind === "pin" ? Theme.space_2 : 0
            width: row.text_width
            spacing: Theme.space_1

            // A reply: an arrow, the answered message's author and how it starts, on one line.
            Item {
                id: reply_line

                visible: row.is_message && !!row.reply
                width: reply_content.x + reply_content.width
                height: visible ? reply_content.height : 0

                Icon {
                    x: -size - Theme.space_1
                    anchors.verticalCenter: parent.verticalCenter
                    size: Theme.icon_small
                    name: "corner-up-left"
                    color: Theme.text_quiet
                }

                Row {
                    id: reply_content

                    spacing: Theme.space_1

                    Label {
                        visible: text !== ""
                        size: "small"
                        strong: true
                        textFormat: Text.StyledText
                        color: row.reply && row.reply.author_color ? row.reply.author_color : Theme.text
                        width: Math.min(implicitWidth, row.text_width / 2)
                        text: row.reply ? Emoji.markup(row.reply.author, Theme.text_small) : ""
                    }

                    Label {
                        size: "small"
                        quiet: true
                        textFormat: Text.StyledText
                        font.italic: !!row.reply && row.reply.notice
                        width: Math.min(implicitWidth, row.text_width - x)
                        text: row.reply ? Emoji.markup(row.reply.text, Theme.text_small) : ""
                    }
                }
            }

            // A group's first message: the avatar beside the name and the time.
            Item {
                id: header

                visible: row.is_message && row.group_start
                width: parent.width
                height: visible ? name_label.height : 0

                Avatar {
                    id: picture

                    x: -row.text_left + Theme.space_4
                    size: Theme.avatar
                    source: row.avatar
                }

                Label {
                    id: name_label

                    strong: true
                    textFormat: Text.StyledText
                    color: row.name_color
                    width: Math.min(implicitWidth, row.text_width - time_label.implicitWidth - Theme.space_2)
                    text: Emoji.markup(row.author, Theme.text_body)
                }

                Label {
                    id: time_label

                    x: name_label.width + Theme.space_2
                    anchors.baseline: name_label.baseline
                    size: "small"
                    quiet: true
                    text: row.time
                }
            }

            // A pin entry: who pinned which message, with a link to all of them, then the time.
            Flow {
                visible: row.kind === "pin"
                width: parent.width

                Repeater {
                    id: sentence_pieces

                    model: row.kind === "pin" ? row.pieces : []

                    delegate: SentencePiece {
                        metrics: body_metrics
                        name_color: row.name_color
                    }
                }

                Label {
                    leftPadding: Theme.space_2
                    height: body_metrics.height
                    verticalAlignment: Text.AlignVCenter
                    size: "small"
                    quiet: true
                    text: row.time
                }

                FontMetrics {
                    id: body_metrics

                    font.pixelSize: Theme.text_body
                }
            }

            // The text: a deleted message says so; unsent messages are quiet until the guild has them.
            FormattedText {
                id: formatted

                visible: row.is_message && row.has_text
                width: row.text_width
                height: visible ? implicitHeight : 0
                list: row.list
                key: row.is_message ? row.key : ""
                version: row.version
                quiet: row.deleted || row.kind === "pending"
            }

            // Attachments: pictures as previews, other files as boxes with the name and size.
            Repeater {
                id: files

                model: row.is_message ? row.attachments : []

                delegate: Item {
                    id: file

                    required property var modelData

                    // The software renderer draws no effects: there the corners stay square.
                    readonly property bool rounded: GraphicsInfo.api !== GraphicsInfo.Software
                    readonly property bool ready: (modelData.animated ? moving.status : still.status) === Image.Ready
                    readonly property real limit_width: Math.min(Theme.preview_width, row.text_width)
                    readonly property real fit: modelData.picture
                        ? Math.min(1, limit_width / modelData.width, Theme.preview_height / modelData.height) : 1

                    width: modelData.picture ? Math.round(modelData.width * fit) : Math.min(row.text_width, file_label.implicitWidth)
                    height: modelData.picture ? Math.round(modelData.height * fit) : Theme.control_medium

                    Rectangle {
                        anchors.fill: parent
                        visible: !file.modelData.picture || !file.ready
                        radius: Theme.radius_small
                        color: Theme.surface_raised
                        border.width: Theme.border_width
                        border.color: Theme.border

                        Label {
                            id: file_label

                            anchors.fill: parent
                            leftPadding: Theme.space_3
                            rightPadding: Theme.space_3
                            verticalAlignment: Text.AlignVCenter
                            horizontalAlignment: file.modelData.picture ? Text.AlignHCenter : Text.AlignLeft
                            elide: Text.ElideMiddle
                            color: file.modelData.picture || !file.modelData.sent ? Theme.text_quiet : Theme.link
                            text: file.modelData.picture ? file.modelData.name : file.modelData.label
                        }
                    }

                    Image {
                        id: still

                        anchors.fill: parent
                        visible: !file.rounded && file.ready && !file.modelData.animated
                        source: file.modelData.picture && !file.modelData.animated ? file.modelData.file : ""
                        sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
                        asynchronous: true
                        fillMode: Image.PreserveAspectFit
                    }

                    AnimatedImage {
                        id: moving

                        anchors.fill: parent
                        visible: !file.rounded && file.ready && file.modelData.animated
                        source: file.modelData.picture && file.modelData.animated ? file.modelData.file : ""
                        asynchronous: true
                        fillMode: Image.PreserveAspectFit
                    }

                    // Corners rounded like every other box.
                    MultiEffect {
                        anchors.fill: parent
                        visible: file.rounded && file.ready
                        source: file.modelData.animated ? moving : still
                        maskEnabled: true
                        maskSource: corners
                        maskThresholdMin: 0.5
                        maskSpreadAtMin: 1
                    }

                    Rectangle {
                        id: corners

                        anchors.fill: parent
                        visible: false
                        layer.enabled: true
                        radius: Theme.radius_small
                    }
                }
            }

            // Reactions: a chip per emoji with its count, wrapping like words, then one to add another.
            Flow {
                visible: row.is_message && row.reactions.length > 0
                width: parent.width
                spacing: Theme.space_1

                Repeater {
                    id: chips

                    model: row.is_message ? row.reactions : []

                    delegate: ReactionChip {
                        required property var modelData
                        required property int index

                        emoji: modelData.emoji
                        count: modelData.count
                        mine: modelData.me
                        hovered: row.hovered && row.stage.hovered_reaction === index
                    }
                }

                ReactionChip {
                    id: add_reaction

                    hovered: row.hovered && row.stage.hovered_reaction === chips.count
                }
            }

            // Unsent messages: why the last attempt failed, and what can be done.
            Label {
                visible: row.status !== ""
                width: parent.width
                size: "small"
                color: row.failed ? Theme.alert : Theme.text_quiet
                text: row.status
            }
        }
    }
}
