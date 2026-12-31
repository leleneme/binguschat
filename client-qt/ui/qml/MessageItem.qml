// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Effects
import QtQuick.Window
import Binguschat
import Binguschat.Design

// Rows are reused as the list scrolls and make only the parts they show. The stage handles the
// pointer and asks the row what is under it with hit().
Item {
    id: row

    required property MessageList list
    required property MessageStage stage

    // Only what every row needs, built or not; the rest is read from `model` by the built content.
    required property int index
    required property string key
    required property string kind
    required property var version
    required property var model

    readonly property bool is_message: kind === "message" || kind === "pending"
    readonly property bool is_entry: is_message || kind === "pin"
    readonly property int text_left: Theme.space_4 + Theme.avatar + Theme.space_3

    // Set by the built content only, so rows away from the view follow neither the pointer nor the focus.
    property bool hovered: false
    property bool keyboard_focus: false
    property var focused_control: null
    property string spoken

    Accessible.role: Accessible.ListItem
    Accessible.focusable: is_entry
    Accessible.focused: activeFocus
    Accessible.name: spoken

    // A reused row lets go of the focus it had for another message.
    ListView.onPooled: {
        if (activeFocus)
            stage.forceActiveFocus();
    }

    width: ListView.view ? ListView.view.width : 0
    height: content.item ? (content.item as Content).implicitHeight : measured >= 0 ? measured : estimate

    // How tall the row is, worked out in C++ before its content is made, then as last measured.
    readonly property real estimate: list.layout_generation > 0 && version !== undefined ? list.height_of(key) : 0
    property real measured: -1

    onEstimateChanged: measured = -1
    onKeyChanged: measured = -1

    // What is under `point` (in the row): see Content.hit.
    function hit(point) {
        const shown = content.item as Content;
        return shown ? shown.hit(point) : { key: row.key, author: false, reply: false, pins: false, reaction: -1, attachment: -1, embed: -1, text: null };
    }

    function controls() {
        const shown = content.item as Content;
        return shown ? shown.controls() : [];
    }

    function text_position(point, clamp, on_character) {
        const shown = content.item as Content;
        return shown ? shown.text_position(point, clamp, on_character) : clamp ? 0 : -1;
    }

    component Header: Item {
        readonly property alias picture: picture
        readonly property alias name: name_label

        implicitHeight: name_label.height

        Avatar {
            id: picture

            x: -row.text_left + Theme.space_4
            size: Theme.avatar
            source: row.model.avatar
        }

        Label {
            id: name_label

            strong: true
            textFormat: Text.StyledText
            color: (row.model.author_color ? row.model.author_color : Theme.text)
            width: Math.min(implicitWidth, row.list.text_width - time_label.implicitWidth - Theme.space_2)
            text: Emoji.markup(row.model.author, Theme.text_body)
        }

        Label {
            id: time_label

            x: name_label.width + Theme.space_2
            anchors.baseline: name_label.baseline
            size: "small"
            quiet: true
            text: row.model.time
        }
    }

    component Sentence: Flow {
        readonly property alias count: pieces.count

        function piece(index) {
            return pieces.itemAt(index) as SentencePiece;
        }

        Repeater {
            id: pieces

            model: row.model.pieces

            delegate: SentencePiece {
                metrics: body_metrics
            }
        }

        Label {
            leftPadding: Theme.space_2
            height: body_metrics.height
            verticalAlignment: Text.AlignVCenter
            size: "small"
            quiet: true
            text: row.model.time
        }

        FontMetrics {
            id: body_metrics

            font.pixelSize: Theme.text_body
        }
    }

    component SentencePiece: Label {
        required property var modelData
        required property FontMetrics metrics

        readonly property string link: modelData.link

        leftPadding: modelData.space ? metrics.advanceWidth(" ") : 0
        strong: link !== ""
        quiet: link === ""
        textFormat: Text.StyledText
        color: link === "author" ? (row.model.author_color ? row.model.author_color : Theme.text) : link !== "" ? Theme.text : Theme.text_quiet
        text: Emoji.markup(modelData.text, Theme.text_body)
    }

    component Files: Column {
        readonly property alias count: boxes.count

        function box(index) {
            return boxes.itemAt(index);
        }

        spacing: Theme.space_1

        Repeater {
            id: boxes

            model: row.model.attachments
            delegate: FileBox { }
        }
    }

    // A picture as a preview, or another file as a box with its name and size.
    component FileBox: Item {
        id: file

        required property var modelData
        required property int index

        // "saved" or "unsaved" for a GIF the user can save, else empty.
        readonly property string saving: row.model.stars[index] ?? ""
        readonly property alias star: star
        readonly property alias open_video: open_video

        readonly property bool picture: modelData.picture
        readonly property bool video: modelData.video !== ""
        readonly property size video_size: video ? row.stage.video_size(modelData.width, modelData.height, Math.min(Theme.preview_width, row.list.text_width)) : Qt.size(0, 0)
        readonly property real fit: picture ? Math.min(1, Math.min(Theme.preview_width, row.list.text_width) / modelData.width, Theme.preview_height / modelData.height) : 1
        readonly property bool ready: preview.item !== null && (preview.item as Preview).ready

        width: video ? video_size.width : picture ? Math.round(modelData.width * fit) : Math.min(row.list.text_width, file_label.implicitWidth)
        height: video ? video_size.height : picture ? Math.round(modelData.height * fit) : Theme.control_medium

        Rectangle {
            anchors.fill: parent
            visible: file.video || !file.picture || !file.ready
            radius: Theme.radius_small
            color: Theme.surface_raised
            border.width: Theme.border_width
            border.color: Theme.border

            Label {
                id: file_label

                anchors.fill: parent
                visible: !file.ready
                leftPadding: Theme.space_3
                rightPadding: Theme.space_3
                topPadding: file.video ? Theme.space_2 : 0
                verticalAlignment: file.video ? Text.AlignTop : Text.AlignVCenter
                horizontalAlignment: file.picture ? Text.AlignHCenter : Text.AlignLeft
                elide: Text.ElideMiddle
                color: file.picture || file.video || !file.modelData.sent ? Theme.text_quiet : Theme.link
                text: file.picture ? file.modelData.name : file.modelData.label
            }
        }

        Loader {
            id: preview

            anchors.fill: parent
            active: (file.picture || file.video) && file.modelData.file !== ""

            sourceComponent: Preview {
                source: file.modelData.file
                animated: file.modelData.animated
            }
        }

        PlayBadge {
            visible: file.video
        }

        OpenVideo {
            id: open_video

            anchors.fill: parent
            item_name: file.modelData.video
            can_save: true
            onSave_requested: row.list.save_attachment(row.key, file.index)
        }

        Rectangle {
            id: star

            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: Theme.space_1
            width: Theme.control_small
            height: width
            radius: width / 2
            color: Theme.scrim
            visible: file.saving !== "" && file.ready && ((row.hovered && row.stage.hovered_attachment === file.index) || row.keyboard_focus)

            Icon {
                anchors.centerIn: parent
                size: Theme.icon_small
                color: Theme.on_scrim
                name: file.saving === "saved" ? "star-filled" : "star"
            }
        }
    }

    component Embeds: Column {
        readonly property alias count: cards.count

        function card(index) {
            return cards.itemAt(index) as EmbedCard;
        }

        spacing: Theme.space_1

        Repeater {
            id: cards

            model: row.model.embeds
            delegate: EmbedCard { }
        }
    }

    // What a linked page says about itself: where it is from, its title and text, and its picture.
    component EmbedCard: Rectangle {
        id: card

        required property var modelData
        required property int index

        readonly property alias title: card_title
        readonly property alias picture: card_picture
        readonly property alias open_video: open_video

        readonly property real room: width - Theme.space_3 * 2
        readonly property bool video: modelData.video !== ""
        readonly property size video_size: video ? row.stage.video_size(modelData.width, modelData.height, room) : Qt.size(0, 0)
        readonly property real fit: modelData.picture ? Math.min(1, room / modelData.width, Theme.preview_height / modelData.height) : 1

        width: Math.min(row.list.text_width, Theme.preview_width + Theme.space_3 * 2)
        height: card_column.height + Theme.space_3 * 2
        radius: Theme.radius_small
        color: Theme.surface_raised
        border.width: Theme.border_width
        border.color: Theme.border

        Column {
            id: card_column

            x: Theme.space_3
            y: Theme.space_3
            width: card.room
            spacing: Theme.space_1

            Label {
                width: parent.width
                size: "small"
                quiet: true
                text: card.modelData.source
            }

            Label {
                id: card_title

                visible: card.modelData.title !== ""
                width: Math.min(implicitWidth, parent.width)
                strong: true
                color: Theme.link
                font.underline: row.hovered && row.stage.hovered_embed === card.index
                textFormat: Text.StyledText
                wrapMode: Text.Wrap
                maximumLineCount: row.stage.embed_title_lines
                text: Emoji.markup(card.modelData.title, Theme.text_body)
            }

            Label {
                visible: card.modelData.description !== ""
                width: parent.width
                textFormat: Text.StyledText
                wrapMode: Text.Wrap
                maximumLineCount: row.stage.embed_lines
                text: Emoji.markup(card.modelData.description, Theme.text_body).replace(/\n/g, "<br>")
            }

            Item {
                id: card_picture

                visible: card.modelData.picture || card.modelData.blocked
                width: card.video ? card.video_size.width : card.modelData.picture ? Math.round(card.modelData.width * card.fit) : parent.width
                height: card.video ? card.video_size.height : card.modelData.picture ? Math.round(card.modelData.height * card.fit) : Theme.control_medium

                Rectangle {
                    anchors.fill: parent
                    visible: !card_preview.item || !(card_preview.item as Preview).ready
                    radius: Theme.radius_small
                    color: Theme.surface
                    border.width: Theme.border_width
                    border.color: Theme.border

                    Label {
                        anchors.fill: parent
                        leftPadding: Theme.space_3
                        rightPadding: Theme.space_3
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideMiddle
                        color: Theme.link
                        text: card.modelData.label
                    }
                }

                Loader {
                    id: card_preview

                    anchors.fill: parent
                    active: card.modelData.picture && card.modelData.file !== ""

                    sourceComponent: Preview {
                        source: card.modelData.file
                        animated: card.modelData.animated
                    }
                }

                PlayBadge {
                    visible: card.video
                }

                OpenVideo {
                    id: open_video

                    anchors.fill: parent
                    item_name: card.modelData.video
                }
            }
        }
    }

    component PlayBadge: Rectangle {
        anchors.centerIn: parent
        width: Theme.control_large
        height: width
        radius: width / 2
        color: Theme.scrim

        Icon {
            anchors.centerIn: parent
            size: Theme.icon_medium
            color: Theme.on_scrim
            name: "play"
        }
    }

    component OpenVideo: Loader {
        id: video_loader

        property string item_name
        property bool can_save: false

        signal save_requested

        active: item_name !== "" && row.list.video !== null && row.list.video.item === item_name

        sourceComponent: VideoSurface {
            id: surface

            player: row.list.video
            can_save: video_loader.can_save

            controls.current: row.focused_control && row.focused_control.controls === controls ? row.focused_control.index : -1
            held: controls.current >= 0

            // The software renderer draws no effects: there the corners stay square.
            layer.enabled: GraphicsInfo.api !== GraphicsInfo.Software
            layer.effect: MultiEffect {
                maskEnabled: true
                maskSource: corners
                maskThresholdMin: 0.5
                maskSpreadAtMin: 1
            }

            onSave_requested: video_loader.save_requested()
            onMenu_requested: at => row.list.request_menu(row.key, "", at)

            Component.onCompleted: row.stage.open_video = surface
            Component.onDestruction: {
                if (row.stage.open_video === surface)
                    row.stage.open_video = null;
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

    component Preview: Item {
        id: preview

        property string source
        property bool animated

        // The software renderer draws no effects: there the corners stay square.
        readonly property bool rounded: GraphicsInfo.api !== GraphicsInfo.Software

        // Once a picture is shown it stays while another size of it loads.
        property bool ready: false

        // The size the picture is decoded at: while the window is resized, the one shown is scaled
        // until the size holds still.
        property size decoded: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)

        onSourceChanged: ready = false
        onWidthChanged: settle.restart()
        onHeightChanged: settle.restart()

        Timer {
            id: settle

            interval: 150
            onTriggered: preview.decoded = Qt.size(preview.width * Screen.devicePixelRatio, preview.height * Screen.devicePixelRatio)
        }

        Image {
            id: still

            anchors.fill: parent
            visible: !preview.rounded && preview.ready && !preview.animated
            source: preview.animated ? "" : preview.source
            sourceSize: preview.decoded
            asynchronous: true
            retainWhileLoading: true
            fillMode: Image.PreserveAspectFit
            onStatusChanged: {
                if (status === Image.Ready)
                    preview.ready = true;
            }
        }

        AnimatedImage {
            id: moving

            anchors.fill: parent
            visible: !preview.rounded && preview.ready && preview.animated
            source: preview.animated ? preview.source : ""
            asynchronous: true

            // Keeping every frame takes hundreds of megabytes in a channel full of GIFs.
            cache: false
            fillMode: Image.PreserveAspectFit
            onStatusChanged: {
                if (status === Image.Ready)
                    preview.ready = true;
            }
        }

        MultiEffect {
            anchors.fill: parent
            visible: preview.rounded && preview.ready
            source: preview.animated ? moving : still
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

    component Reactions: Flow {
        readonly property alias count: chips.count

        function chip(index) {
            return index === chips.count ? adder : chips.itemAt(index);
        }

        spacing: Theme.space_1

        Repeater {
            id: chips

            model: row.model.reactions

            delegate: ReactionChip {
                required property var modelData
                required property int index

                emoji: modelData.emoji
                custom: modelData.custom || modelData.name !== ""
                custom_name: modelData.custom ? "" : modelData.name
                custom_picture: modelData.picture
                custom_animated: modelData.animated
                count: modelData.count
                mine: modelData.me
                hovered: row.hovered && row.stage.hovered_reaction === index
            }
        }

        ReactionChip {
            id: adder

            hovered: row.hovered && row.stage.hovered_reaction === chips.count
        }
    }

    // Everything the row shows, made only near the view.
    component Content: Item {
        width: row.width
        implicitHeight: row.is_entry ? day.height + body.height : marker.height

        onImplicitHeightChanged: row.measured = implicitHeight
        Component.onCompleted: row.measured = implicitHeight
        Component.onDestruction: {
            row.hovered = false;
            row.keyboard_focus = false;
            row.focused_control = null;
            row.spoken = "";
        }

        Binding {
            target: row
            property: "hovered"
            value: row.stage.hovered_key === row.key
        }

        Binding {
            target: row
            property: "keyboard_focus"
            value: row.is_entry && row.stage.keyboard && row.stage.has_focus && row.stage.focus_key === row.key
        }

        Binding {
            target: row
            property: "focused_control"
            value: row.keyboard_focus && row.stage.control >= 0 ? row.controls()[row.stage.control] ?? null : null
        }

        Binding {
            target: row
            property: "spoken"
            value: row.focused_control ? row.focused_control.label : row.version !== undefined ? row.list.spoken(row.key) : ""
        }

        // What is under `point` (in the row): the author, the replied or pinned message, the channel's
        // pins, a reaction or the add button after them (their count), an attachment, a link preview's
        // title or picture, or a link or hidden spoiler in the text.
        function hit(point) {
            let found = { key: row.key, author: false, reply: false, pins: false, reaction: -1, attachment: -1, star: false, embed: -1, embed_picture: false, link: "", text: null };

            if (!row.is_entry)
                return found;

            const head = header.item as Header;
            found.author = !!head && (within(head.picture, point) || within(head.name, point));
            found.reply = within(reply_line.item, point);

            const pin = sentence.item as Sentence;

            for (let i = 0; pin && i < pin.count; ++i) {
                const piece = pin.piece(i);

                if (piece.link !== "" && within(piece, point)) {
                    found.author = found.author || piece.link === "author";
                    found.reply = found.reply || piece.link === "message";
                    found.pins = piece.link === "pins";
                }
            }

            const chips = reactions_row.item as Reactions;

            for (let i = 0; chips && i <= chips.count; ++i) {
                if (within(chips.chip(i), point))
                    found.reaction = i;
            }

            const boxes = files.item as Files;

            for (let i = 0; boxes && i < boxes.count; ++i) {
                if (within(boxes.box(i), point)) {
                    found.attachment = i;
                    found.star = within(boxes.box(i).star, point);
                    found.link = row.model.attachments[i].link;
                }
            }

            const cards = embeds.item as Embeds;

            for (let i = 0; cards && i < cards.count; ++i) {
                const card = cards.card(i);

                if (within(card, point)) {
                    found.link = card.modelData.url;
                    found.embed_picture = within(card.picture, point);

                    if (found.embed_picture || within(card.title, point))
                        found.embed = i;
                }
            }

            if (!row.model.deleted && within(formatted, point)) {
                const text_hit = row.list.hit(row.key, formatted.mapFromItem(row, point.x, point.y));

                if (text_hit.url !== undefined && (text_hit.url !== "" || text_hit.spoiler >= 0))
                    found.text = text_hit;
                else if (text_hit.tip !== undefined)
                    found.tip = text_hit.tip;
            }

            return found;
        }

        // What the keyboard reaches in this row, in reading order, each with its place in the row and
        // what a screen reader says for it.
        function controls() {
            let found = [];

            if (!row.is_entry)
                return found;

            function add(item, kind, index, label, radius) {
                if (!item || !item.visible)
                    return null;

                const at = item.mapToItem(row, 0, 0);
                const control = { x: at.x, y: at.y, width: item.width, height: item.height, kind: kind, index: index, label: label, radius: radius };
                found.push(control);
                return control;
            }

            // Those of a video that is open; they may be hidden now, but show once the keyboard is on one.
            function add_video(loader) {
                const surface = loader.item as VideoSurface;
                const targets = surface ? surface.controls.targets() : [];

                for (let i = 0; i < targets.length; ++i) {
                    const at = targets[i].mapToItem(row, 0, 0);

                    found.push({
                        x: at.x, y: at.y, width: targets[i].width, height: targets[i].height, radius: 0,
                        kind: "video", index: i, controls: surface.controls, target: targets[i],
                        label: surface.controls.label(targets[i])
                    });
                }
            }

            function video_label(loader, closed) {
                return !loader.item ? closed : row.list.video.playing ? qsTrId("video.pause") : qsTrId("video.play");
            }

            const head = header.item as Header;

            if (head)
                add(head.name, "author", 0, qsTrId("message.profile").arg(row.model.author), 0);

            add(reply_line.item, "reply", 0, qsTrId("message.go_message_replies"), 0);

            const pin = sentence.item as Sentence;

            for (let i = 0; pin && i < pin.count; ++i) {
                const piece = pin.piece(i);

                if (piece.link === "author")
                    add(piece, "author", 0, qsTrId("message.profile").arg(row.model.author), 0);
                else if (piece.link === "message")
                    add(piece, "reply", 0, qsTrId("message.go_pinned_message"), 0);
                else if (piece.link === "pins")
                    add(piece, "pins", 0, qsTrId("message.see_all_pinned_messages"), 0);
            }

            if (formatted.visible && !row.model.deleted) {
                const targets = row.list.targets(row.key);

                for (let i = 0; i < targets.length; ++i) {
                    const target = targets[i];
                    const at = formatted.mapToItem(row, target.x, target.y);

                    found.push({
                        x: at.x, y: at.y, width: target.width, height: target.height, radius: 0,
                        kind: target.spoiler >= 0 ? "spoiler" : "link", index: target.spoiler,
                        url: target.url, masked: target.masked,
                        label: target.spoiler >= 0 ? qsTrId("message.hidden_spoiler") : qsTrId("message.link").arg(target.url)
                    });
                }
            }

            const boxes = files.item as Files;

            for (let i = 0; boxes && i < boxes.count; ++i) {
                const attachment = row.model.attachments[i];
                const control = add(boxes.box(i), "attachment", i, attachment.video !== "" ? video_label(boxes.box(i).open_video, qsTrId("message.play_video").arg(attachment.name)) : attachment.link !== "" ? qsTrId("message.image").arg(attachment.name) : qsTrId("message.attachment").arg(attachment.name), Theme.radius_small);

                if (control)
                    control.url = attachment.link;

                add_video(boxes.box(i).open_video);
                add(boxes.box(i).star, "star", i, row.model.stars[i] === "saved" ? qsTrId("message.remove_from_saved_gifs") : qsTrId("message.save_gif"), Theme.control_small / 2);
            }

            const cards = embeds.item as Embeds;

            for (let i = 0; cards && i < cards.count; ++i) {
                const card = cards.card(i);
                const title = add(card.title, "link", i, qsTrId("message.link").arg(card.modelData.title), 0);

                if (title) {
                    title.url = card.modelData.url;
                    title.masked = false;
                }

                if (card.video) {
                    add(card.picture, "embed", i, video_label(card.open_video, qsTrId("message.play_linked_video").arg(card.modelData.title)), Theme.radius_small);
                    add_video(card.open_video);
                } else if (card.modelData.blocked)
                    add(card.picture, "embed", i, card.modelData.label, Theme.radius_small);
            }

            const chips = reactions_row.item as Reactions;

            for (let i = 0; chips && i <= chips.count; ++i)
                add(chips.chip(i), "reaction", i, i < chips.count ? row.model.reactions[i].tip : qsTrId("message.add_reaction"), Theme.radius_small);

            return found;
        }

        // The place in the text at `point` (in the row), or -1; see MessageList.position.
        function text_position(point, clamp, on_character) {
            if (!row.is_message)
                return clamp ? 0 : -1;

            return row.list.position(row.key, formatted.mapFromItem(row, point.x, point.y), clamp, on_character);
        }

        function within(item, point) {
            if (!item || !item.visible)
                return false;

            const at = item.mapFromItem(row, point.x, point.y);
            return at.x >= 0 && at.y >= 0 && at.x < item.width && at.y < item.height;
        }

        // The channel's start, or the history loading at either end.
        Loader {
            id: marker

            active: !row.is_entry
            width: row.width

            sourceComponent: row.kind === "start" ? start : loading
        }

        Component {
            id: loading

            Item {
                implicitHeight: Theme.control_large + Theme.space_4

                Row {
                    anchors.centerIn: parent
                    spacing: Theme.space_2

                    Spinner {
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        quiet: true
                        text: row.kind === "older" ? qsTrId("message.loading_older_messages")
                            : row.list.browsing ? qsTrId("message.loading_more")
                            : qsTrId("message.loading_newer_messages")
                    }
                }
            }
        }

        Component {
            id: start

            Column {
                leftPadding: Theme.space_4
                rightPadding: Theme.space_4
                topPadding: Theme.space_5
                bottomPadding: Theme.space_3
                spacing: Theme.space_1

                Label {
                    width: parent.width - Theme.space_4 * 2
                    size: "title"
                    strong: true
                    text: row.model.title === "" ? qsTrId("message.beginning_channel") : qsTrId("message.welcome").arg("#" + row.model.title)
                }

                Label {
                    width: parent.width - Theme.space_4 * 2
                    quiet: true
                    wrapMode: Text.Wrap
                    text: row.model.title === "" ? qsTrId("message.there_no_older_messages") : qsTrId("message.start_channel").arg("#" + row.model.title)
                }
            }
        }

        Loader {
            id: day

            active: row.is_entry && row.model.day_start
            width: row.width
            height: active ? implicitHeight : 0

            sourceComponent: Item {
                implicitHeight: date_label.implicitHeight + Theme.space_4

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
                    text: row.model.date
                }

                Divider {
                    anchors.verticalCenter: parent.verticalCenter
                    x: date_label.x + date_label.width + Theme.space_2
                    width: row.width - Theme.space_4 - x
                }
            }
        }

        Item {
            id: body

            visible: row.is_entry
            y: day.height
            width: row.width
            height: visible ? Math.max(column.y + column.height, header.active ? column.y + header.y + Theme.avatar : 0) + Theme.space_1 : 0

            Rectangle {
                anchors.fill: parent
                visible: row.model.mentions_me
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
                visible: row.hovered || row.keyboard_focus
                color: Theme.text
                opacity: Theme.quiet_tint
            }

            // The focused message, drawn inside it so neighbors do not cover it.
            Rectangle {
                anchors.fill: parent
                anchors.margins: Theme.focus_width
                visible: row.keyboard_focus && !row.focused_control
                radius: Theme.radius_small
                color: "transparent"
                border.color: Theme.accent
                border.width: Theme.focus_width
            }

            // The pin in the avatar's column, beside the sentence.
            Loader {
                active: row.kind === "pin"
                x: Theme.space_4 + (Theme.avatar - Theme.icon_small) / 2
                y: column.y + Theme.space_1 / 2

                sourceComponent: Icon {
                    size: Theme.icon_small
                    name: "pin"
                    color: Theme.text_quiet
                }
            }

            // A continuing message shows its time in the margin when hovered.
            Loader {
                active: row.is_message && !row.model.group_start && row.hovered
                x: Theme.space_1
                y: column.y
                width: row.text_left - Theme.space_2 - x

                sourceComponent: Label {
                    horizontalAlignment: Text.AlignRight
                    size: "small"
                    quiet: true
                    text: row.model.time
                }
            }

            Column {
                id: column

                x: row.text_left
                y: row.model.group_start || row.kind === "pin" ? Theme.space_2 : 0
                width: row.list.text_width
                spacing: Theme.space_1

                Loader {
                    id: reply_line

                    active: row.is_message && !!row.model.reply
                    visible: active

                    sourceComponent: Item {
                        implicitWidth: reply_content.implicitWidth
                        implicitHeight: reply_content.implicitHeight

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
                                color: row.model.reply.author_color ? row.model.reply.author_color : Theme.text
                                width: Math.min(implicitWidth, row.list.text_width / 2)
                                text: Emoji.markup(row.model.reply.author, Theme.text_small)
                            }

                            Label {
                                size: "small"
                                quiet: true
                                textFormat: Text.StyledText
                                font.italic: row.model.reply.notice
                                width: Math.min(implicitWidth, row.list.text_width - x)
                                text: Emoji.markup(row.model.reply.text, Theme.text_small)
                            }
                        }
                    }
                }

                Loader {
                    id: header

                    active: row.is_message && row.model.group_start
                    visible: active
                    width: parent.width

                    sourceComponent: Header { }
                }

                // A pin entry: who pinned which message, with a link to all of them, then the time.
                Loader {
                    id: sentence

                    active: row.kind === "pin"
                    visible: active
                    width: parent.width

                    sourceComponent: Sentence { }
                }

                // The text: a deleted message says so; unsent messages are quiet until the guild has them.
                FormattedText {
                    id: formatted

                    visible: row.is_message && row.model.has_text
                    width: row.list.text_width
                    height: visible ? implicitHeight : 0
                    list: row.list
                    key: row.is_message ? row.key : ""
                    version: row.version
                    quiet: row.model.deleted || row.kind === "pending"
                }

                Loader {
                    id: files

                    active: row.is_message && row.model.attachments.length > 0
                    visible: active
                    width: parent.width

                    sourceComponent: Files { }
                }

                Loader {
                    id: embeds

                    active: row.is_message && row.model.embeds.length > 0
                    visible: active
                    width: parent.width

                    sourceComponent: Embeds { }
                }

                Loader {
                    id: reactions_row

                    active: row.is_message && row.model.reactions.length > 0
                    visible: active
                    width: parent.width

                    sourceComponent: Reactions { }
                }

                // Unsent messages: why the last attempt failed, and what can be done.
                Loader {
                    active: row.model.status !== ""
                    visible: active
                    width: parent.width

                    sourceComponent: Label {
                        size: "small"
                        color: row.model.failed ? Theme.alert : Theme.text_quiet
                        text: row.model.status
                    }
                }
            }
        }

        Item {
            // A video draws its own.
            visible: !!row.focused_control && row.focused_control.kind !== "video"
            x: row.focused_control ? row.focused_control.x : 0
            y: row.focused_control ? row.focused_control.y : 0
            width: row.focused_control ? row.focused_control.width : 0
            height: row.focused_control ? row.focused_control.height : 0

            FocusRing {
                control_radius: row.focused_control ? row.focused_control.radius : 0
            }
        }
    }

    Loader {
        id: content

        active: row.index >= row.stage.build_first && row.index <= row.stage.build_last
        sourceComponent: Content { }
    }
}
