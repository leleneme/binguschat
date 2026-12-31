// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// The arrow keys move between messages. Tab does too, stopping at each message's controls, and leaves
// the list after the last one.
Rectangle {
    id: root

    required property MessageList list

    // How close to either end before more history is asked for.
    readonly property int page_margin: 300

    readonly property int text_left: Theme.space_4 + Theme.avatar + Theme.space_3

    // The user is at the bottom: new messages keep them there. Browsing starts at the top instead.
    property bool stick: !list.browsing

    // The view is being moved by the stage, not the user.
    property bool adjusting: false

    // What the pointer is over, for the rows to show.
    property string hovered_key
    property int hovered_reaction: -1
    property int hovered_attachment: -1
    property int hovered_embed: -1

    // The most lines a link preview shows of its title and text.
    readonly property int embed_title_lines: 2
    readonly property int embed_lines: 6
    property string tip

    // The smallest box a video gets, for its controls to fit.
    readonly property int video_width: 240
    readonly property int video_height: Theme.control_large * 3

    // The box of the open video, which handles the pointer itself.
    property Item open_video: null

    function video_size(width, height, room) {
        const fit = Math.min(room / width, Theme.preview_height / height);
        return Qt.size(Math.min(room, Math.max(video_width, Math.round(width * fit))), Math.max(video_height, Math.round(height * fit)));
    }

    // The first visible message and its place, kept while rows change.
    property string anchor_key
    property real anchor_offset
    property real anchor_below

    // Room kept below the messages for the newer ones that were dropped.
    property real newer_space: 0

    // The step of wheels, a line of text with the space between messages.
    readonly property real line: Theme.space_5

    // The message the keyboard is on, and which of its controls, or -1 for the message itself.
    property string focus_key
    property int control: -1

    // The focus was moved by keys, so it is shown.
    property bool keyboard: false

    // Once a page key or Home or End finished scrolling, where the focus goes.
    property string refocus

    readonly property bool has_focus: activeFocus || view.activeFocus

    // The rows whose content is made: those in view and a screen to either side.
    property int build_first: 0
    property int build_last: -1

    // Browsing, the panel around the list draws its ground.
    color: list.browsing ? "transparent" : Theme.surface
    focus: true
    activeFocusOnTab: true

    // Coming in by the keyboard, the focus goes to a message.
    Component.onCompleted: list.watch_focus(root)

    Accessible.role: Accessible.List
    Accessible.name: qsTrId("message.messages")

    FontMetrics {
        id: body_font

        font.pixelSize: Theme.text_body
    }

    // The text is laid out and drawn in C++, with the same tokens.
    Binding { target: root.list; property: "text_width"; value: Math.max(60, view.width - root.text_left - Theme.space_4) }
    Binding { target: root.list; property: "text_font"; value: body_font.font }
    Binding { target: root.list; property: "text_color"; value: Theme.text }
    Binding { target: root.list; property: "quiet_color"; value: Theme.text_quiet }
    Binding { target: root.list; property: "link_color"; value: Theme.link }
    Binding { target: root.list; property: "line_color"; value: Theme.border }
    Binding { target: root.list; property: "surface_color"; value: Theme.surface }
    Binding { target: root.list; property: "selection_color"; value: Theme.text_selection }
    Binding { target: root.list; property: "on_selection_color"; value: Theme.on_text_selection }

    // The rows' heights are worked out in C++ from these, the same tokens and labels MessageItem uses.
    Binding {
        target: root.list
        property: "row_metrics"

        value: ({
            gap: Theme.space_1,
            group_top: Theme.space_2,
            bottom: Theme.space_1,
            avatar: Theme.avatar,
            day: date_probe.implicitHeight + Theme.space_4,
            reply: reply_probe.implicitHeight,
            name: name_probe.implicitHeight,
            sentence: Math.max(sentence_probe.implicitHeight, body_font.height),
            status: status_probe.implicitHeight,
            file: Theme.control_medium,
            preview_width: Theme.preview_width,
            preview_height: Theme.preview_height,
            video_height: root.video_height,
            chip: Theme.control_small,
            chip_gap: Theme.space_1,
            chip_spacing: Theme.space_1,
            chip_padding: Theme.space_2,
            chip_icon: Theme.icon_small,
            count_font: count_probe.font,
            title_font: name_probe.font,
            body: body_probe.implicitHeight,
            embed_padding: Theme.space_3,
            embed_title_lines: root.embed_title_lines,
            embed_lines: root.embed_lines,
            loading: Theme.control_large + Theme.space_4,
            start: Theme.space_5 + title_probe.implicitHeight + Theme.space_1 + body_probe.implicitHeight + Theme.space_3
        })
    }

    Item {
        visible: false

        Label { id: date_probe; size: "small"; strong: true; text: "X" }
        Label { id: reply_probe; size: "small"; strong: true; textFormat: Text.StyledText; text: Emoji.markup("X", Theme.text_small) }
        Label { id: name_probe; strong: true; textFormat: Text.StyledText; text: Emoji.markup("X", Theme.text_body) }
        Label { id: sentence_probe; strong: true; textFormat: Text.StyledText; text: Emoji.markup("X", Theme.text_body) }
        Label { id: status_probe; size: "small"; text: "X" }
        Label { id: count_probe; size: "small"; strong: true; text: "1" }
        Label { id: title_probe; size: "title"; strong: true; text: "X" }
        Label { id: body_probe; text: "X" }
    }

    function update_built() {
        const top = view.originY;
        const bottom = Math.max(top, content_end() - 1);

        build_first = Math.max(0, view.indexAt(1, Math.max(top, Math.min(bottom, view.contentY - view.height))));
        build_last = view.indexAt(1, Math.max(top, Math.min(bottom, view.contentY + view.height * 2)));
    }

    // Where the messages end, above the space kept for newer ones.
    function content_end() {
        return view.originY + view.contentHeight - newer_space;
    }

    function at_end() {
        return view.contentY + view.height >= view.originY + view.contentHeight - 4;
    }

    function check_ends() {
        if (view.contentY - view.originY < page_margin)
            list.near_top();

        // Scrolled to the bottom of the space kept for newer messages: back to the latest.
        if (stick && newer_space > 0)
            list.to_latest();
        else if (content_end() - view.contentY - view.height < page_margin)
            list.near_bottom();
    }

    function move_to(y) {
        const top = view.originY;
        const bottom = Math.max(top, view.originY + view.contentHeight - view.height);
        return Math.max(top, Math.min(bottom, y));
    }

    // Scrolls by `distance`, gliding for wheel notches and keys, at once for touchpads.
    function scroll_by(distance, glide) {
        const from = glide && scroller.running ? scroller.to : view.contentY;
        const to = move_to(from + distance);

        scroller.stop();

        if (glide) {
            scroller.from = view.contentY;
            scroller.to = to;
            scroller.start();
        } else {
            view.contentY = to;
        }
    }

    function to_end() {
        scroller.stop();
        adjusting = true;
        view.positionViewAtEnd();
        adjusting = false;
        stick = true;
        Qt.callLater(check_ends);
    }

    function keep_bottom() {
        if (stick && !list.browsing && !adjusting && !scroller.running)
            to_end();
    }

    function focused_item() {
        const index = focus_key === "" ? -1 : list.index_of(focus_key);
        return index < 0 ? null : view.itemAtIndex(index) as MessageItem;
    }

    function set_focus(key) {
        focus_key = key;
        control = -1;
    }

    // Scrolls the least to show a part of the view's content, its top when it does not fit.
    function reveal(top, height) {
        const margin = Theme.space_2;
        scroller.stop();

        if (top - margin < view.contentY || height + margin * 2 > view.height)
            view.contentY = move_to(top - margin);
        else if (top + height + margin > view.contentY + view.height)
            view.contentY = move_to(top + height + margin - view.height);
    }

    function show_focus() {
        const index = focus_key === "" ? -1 : list.index_of(focus_key);

        if (index < 0)
            return;

        let item = view.itemAtIndex(index) as MessageItem;

        if (!item) {
            scroller.stop();
            adjusting = true;
            view.positionViewAtIndex(index, ListView.Contain);
            adjusting = false;
            stick = at_end();
            Qt.callLater(check_ends);
            item = view.itemAtIndex(index) as MessageItem;
        }

        if (!item)
            return;

        const focused = control >= 0 ? item.controls()[control] : null;

        if (focused)
            reveal(item.y + focused.y, focused.height);
        else
            reveal(item.y, item.height);

        item.forceActiveFocus();
    }

    function in_view(item) {
        return !!item && item.y + item.height > view.contentY && item.y < view.contentY + view.height;
    }

    // The message nearest to a place in the view, looking `step` rows away first.
    function entry_near(y, step) {
        const at = view.indexAt(view.width / 2, view.contentY + y);
        const start = at >= 0 ? at : y <= 0 ? 0 : view.count - 1;

        for (let distance = 0; distance < view.count; ++distance) {
            for (const index of [start + distance * step, start - distance * step]) {
                if (list.is_entry(index))
                    return list.key_at(index);
            }
        }

        return "";
    }

    // The message before or after the focused one, or empty.
    function neighbor(direction) {
        for (let index = list.index_of(focus_key) + direction; index >= 0 && index < view.count; index += direction) {
            if (list.is_entry(index))
                return list.key_at(index);
        }

        return "";
    }

    // Moves the focus to the previous or next message, or scrolls on toward history still to come.
    function step(direction) {
        const index = focus_key === "" ? -1 : list.index_of(focus_key);

        if (index < 0 || !in_view(focused_item())) {
            set_focus(entry_near(view.height / 2, direction));
            show_focus();
            return;
        }

        const next = neighbor(direction);

        if (next === "") {
            scroll_by(direction * line * 3, true);
            return;
        }

        set_focus(next);
        show_focus();
    }

    // In the window, as all points given to the list.
    function control_point(item, focused) {
        if (focused)
            return item.mapToItem(null, focused.x, focused.y + focused.height);

        return item.mapToItem(null, text_left, item.height);
    }

    function activate() {
        const item = focused_item();
        const focused = item && control >= 0 ? item.controls()[control] : null;

        if (!focused && item && list.browsing) {
            list.choose(focus_key);
            return true;
        }

        if (!focused)
            return false;

        const point = control_point(item, focused);

        if (focused.kind === "author")
            list.click_author(focus_key, point);
        else if (focused.kind === "reply")
            list.click_reply(focus_key);
        else if (focused.kind === "pins")
            list.pins_requested();
        else if (focused.kind === "spoiler") {
            // The spoiler is gone; the message reads again with its text.
            list.reveal_spoiler(focus_key, focused.index);
            control = -1;
            show_focus();
        }
        else if (focused.kind === "link")
            list.open_link(focused.url, focused.masked);
        else if (focused.kind === "star")
            list.toggle_saved_gif(focus_key, focused.index);
        else if (focused.kind === "attachment")
            list.click_attachment(focus_key, focused.index);
        else if (focused.kind === "embed")
            list.click_embed_picture(focus_key, focused.index);
        else if (focused.kind === "reaction")
            list.click_reaction(focus_key, focused.index, point);
        else if (focused.kind === "video")
            focused.controls.activate(focused.target);

        return true;
    }

    // Whether the focused control takes the left and right keys.
    function adjust(direction) {
        const item = focused_item();
        const focused = item && control >= 0 ? item.controls()[control] : null;
        return !!focused && focused.kind === "video" && focused.controls.adjust(focused.target, direction);
    }

    function open_menu() {
        const item = focused_item();

        if (!item)
            return;

        const focused = control >= 0 ? item.controls()[control] : null;
        list.request_menu(focus_key, focused && focused.url ? focused.url : "", control_point(item, focused));
    }

    // A wheel notch scrolls by lines, a touchpad by its own distance. Only touchpads report a phase:
    // a wheel's pixels are too few to scroll by.
    function wheel(event) {
        const gesture = event.phase !== Qt.NoScrollPhase && (event.pixelDelta.x !== 0 || event.pixelDelta.y !== 0);
        list.wheeled(gesture ? 0 : event.angleDelta.y / 120, gesture ? event.pixelDelta.y : 0);
    }

    Connections {
        target: root.list

        function onCleared() {
            root.newer_space = 0;
            root.stick = !root.list.browsing;
            root.set_focus("");
        }

        function onFocus_entered() {
            root.keyboard = true;

            if (!root.in_view(root.focused_item()))
                root.set_focus(root.list.browsing ? root.entry_near(0, 1) : root.entry_near(view.height - 1, -1));

            root.control = -1;
            root.show_focus();
        }

        function onTab_pressed(forward) {
            const item = root.focused_item();

            if (!item)
                return;

            const count = item.controls().length;

            if (!root.keyboard) {
                // The message that was clicked comes first.
                root.keyboard = true;
                root.control = -1;
            } else if (forward && root.control + 1 < count) {
                ++root.control;
            } else if (!forward && root.control >= 0) {
                root.control = Math.min(root.control, count) - 1;
            } else {
                const next = root.neighbor(forward ? 1 : -1);

                if (next === "") {
                    root.control = -1;
                    return;
                }

                root.set_focus(next);
                root.show_focus();

                // Back into the message by its last control.
                if (!forward)
                    root.control = root.focused_item().controls().length - 1;
            }

            root.list.keep_tab();
            root.show_focus();
        }

        function onReplacing() {
            root.anchor_key = "";

            if (root.stick)
                return;

            for (let i = Math.max(0, view.indexAt(0, view.contentY)); i < view.count; ++i) {
                const item = view.itemAtIndex(i) as MessageItem;

                if (!item || item.y > view.contentY + view.height)
                    break;

                if (item.y + item.height >= view.contentY && item.is_message) {
                    root.anchor_key = item.key;
                    root.anchor_offset = item.y - view.contentY;
                    root.anchor_below = root.content_end() - item.y;
                    break;
                }
            }
        }

        function onReplaced(reveal, had_newer, has_newer) {
            scroller.stop();

            // The bottom of a window with newer history and no space kept for it is where the newer
            // page goes in, not a place to follow.
            const follow = !root.list.browsing && root.stick && reveal === "" && !(had_newer && root.newer_space === 0);

            if (!has_newer || reveal !== "")
                root.newer_space = 0;

            if (reveal !== "")
                return;

            if (follow) {
                root.to_end();
                return;
            }

            const index = root.anchor_key === "" ? -1 : root.list.index_of(root.anchor_key);

            if (index >= 0) {
                root.adjusting = true;
                view.forceLayout();
                view.positionViewAtIndex(index, ListView.Beginning);
                view.contentY -= root.anchor_offset;

                // Newer messages dropped below leave their height behind, so the scroll bar keeps its
                // size and place while they are paged in again.
                const item = view.itemAtIndex(index) as MessageItem;

                if (item && has_newer)
                    root.newer_space = Math.max(0, root.newer_space + root.anchor_below - (root.content_end() - item.y));

                root.adjusting = false;
            }

            root.stick = root.at_end();
            Qt.callLater(root.check_ends);
        }

        function onReveal_requested(key, center) {
            const index = root.list.index_of(key);

            if (index < 0)
                return;

            scroller.stop();
            root.adjusting = true;
            view.positionViewAtIndex(index, center ? ListView.Center : ListView.Contain);
            root.adjusting = false;
            root.stick = !center && root.at_end();
            Qt.callLater(root.check_ends);
        }

        function onWheeled(notches, pixels) {
            root.refocus = "";

            if (pixels !== 0)
                root.scroll_by(-pixels, false);
            else
                root.scroll_by(-notches * root.list.wheel_lines * root.line, true);
        }

        function onBottom_requested() {
            root.to_end();
        }
    }

    Banner {
        id: status

        anchors.left: parent.left
        anchors.right: bar.left
        anchors.top: parent.top
        anchors.margins: Theme.space_2
        visible: root.list.status !== ""
        kind: root.list.status_failed ? "alert" : "info"
        text: root.list.status
    }

    ListView {
        id: view

        // Nothing is drawn as a highlight; without this its empty item glides after the current row.
        highlightFollowsCurrentItem: false

        anchors.left: parent.left
        anchors.top: status.visible ? status.bottom : parent.top
        anchors.topMargin: status.visible ? Theme.space_2 : 0
        anchors.bottom: parent.bottom
        anchors.right: bar.left

        // Rows scroll under the status line, not over it.
        clip: status.visible

        model: root.list.model
        boundsBehavior: Flickable.StopAtBounds
        acceptedButtons: Qt.NoButton
        reuseItems: true

        // Every loaded row exists, light until near the view, so the content's height is the rows'
        // own and the scroll bar holds still; a window keeps at most 1,000 messages.
        cacheBuffer: 100000000
        keyNavigationEnabled: false

        delegate: MessageItem {
            list: root.list
            stage: root
        }

        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: event => root.wheel(event)
        }

        footer: Item {
            width: view.width
            height: root.newer_space
        }

        T.ScrollBar.vertical: bar

        onContentYChanged: {
            root.update_built();

            if (root.adjusting)
                return;

            root.stick = root.at_end();
            root.check_ends();
        }

        onHeightChanged: {
            root.update_built();
            root.keep_bottom();
        }

        onCountChanged: root.update_built()
        onContentHeightChanged: {
            root.update_built();
            root.keep_bottom();
        }

        NumberAnimation {
            id: scroller

            target: view
            property: "contentY"
            duration: Theme.quick
            easing.type: Theme.easing

            onFinished: {
                if (root.refocus === "")
                    return;

                const place = root.refocus;
                root.refocus = "";

                if (place === "first")
                    root.set_focus(root.entry_near(0, 1));
                else if (place === "last")
                    root.set_focus(root.entry_near(view.height - 1, -1));
                else
                    root.set_focus(root.entry_near(view.height / 2, 1));

                const item = root.focused_item();

                if (item)
                    item.forceActiveFocus();
            }
        }
    }

    // Beside the messages, never over them, and always there, faded at rest.
    ScrollBar {
        id: bar

        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        policy: T.ScrollBar.AlwaysOn
    }

    MouseArea {
        id: pointer

        // A press on text that may become a selection, and whether it was dragged yet.
        property bool selecting: false
        property bool dragged: false

        // The release that ends a double click, or a shift-click, is not a click.
        property bool ignore_release: false

        property point press_point
        property point last_point

        // A double click selected a word; a click soon after it selects the block.
        property real word_time: 0
        property point word_point

        // An author click waits out the double-click interval before it is reported.
        property string pending_author
        property point pending_point

        anchors.fill: view
        hoverEnabled: true
        preventStealing: true

        containmentMask: QtObject {
            function contains(point: point): bool {
                if (point.x < 0 || point.y < 0 || point.x >= pointer.width || point.y >= pointer.height)
                    return false;

                const video = root.open_video;
                return !video || !video.visible || !video.contains(video.mapFromItem(pointer, point.x, point.y));
            }
        }

        acceptedButtons: Qt.LeftButton | Qt.RightButton

        function row_at(x, y) {
            const item = view.itemAt(x + view.contentX, y + view.contentY) as MessageItem;
            return item ? { item: item, point: item.mapFromItem(pointer, x, y) } : null;
        }

        function hit_at(x, y) {
            const found = row_at(x, y);
            return found ? found.item.hit(found.point) : { key: "", author: false, reply: false, pins: false, reaction: -1, attachment: -1, embed: -1, text: null };
        }

        function clickable(found) {
            return found.author || found.reply || found.pins || found.reaction >= 0 || found.attachment >= 0 || found.embed >= 0;
        }

        // The place in the text under a point; with `clamp`, the nearest one for points off the text,
        // above or below the rows included.
        function cursor_at(x, y, clamp, on_character) {
            if (clamp)
                x = Math.max(0, Math.min(x, width - 1));

            let found = row_at(x, y);

            if (!found) {
                if (!clamp || view.count === 0)
                    return null;

                const edge = y < 0 ? view.contentY + 1 : Math.min(view.contentY + view.height, view.originY + view.contentHeight) - 1;
                const item = view.itemAt(x + view.contentX, edge) as MessageItem;

                if (!item)
                    return null;

                const point = item.mapFromItem(pointer, x, y);
                found = { item: item, point: Qt.point(point.x, y < 0 ? -1 : item.height + 1) };
            }

            const position = found.item.text_position(found.point, clamp, !!on_character);
            return position < 0 ? null : { key: found.item.key, position: position };
        }

        function select_unit(x, y) {
            const cursor = cursor_at(x, y, false, true);

            if (!cursor)
                return false;

            const repeated = word_time > 0 && Date.now() - word_time <= root.list.double_click_interval
                && Math.abs(x - word_point.x) + Math.abs(y - word_point.y) <= root.list.drag_distance;

            if (!root.list.select_unit(cursor.key, cursor.position, repeated))
                return false;

            selecting = false;

            if (repeated) {
                word_time = 0;
            } else {
                word_time = Date.now();
                word_point = Qt.point(x, y);
            }

            return true;
        }

        function extend(x, y) {
            last_point = Qt.point(x, y);
            const cursor = cursor_at(x, y, true);

            if (cursor)
                root.list.extend(cursor.key, cursor.position);
        }

        function hover(x, y) {
            const found = hit_at(x, y);

            root.hovered_key = found.key;
            root.hovered_reaction = found.reaction;
            root.hovered_attachment = found.attachment;
            root.hovered_embed = found.embed;

            if (found.reaction >= 0) {
                const item = row_at(x, y).item;
                root.tip = found.reaction < item.model.reactions.length ? item.model.reactions[found.reaction].tip : qsTrId("message.add_reaction");
            } else if (found.star) {
                root.tip = row_at(x, y).item.model.stars[found.attachment] === "saved" ? qsTrId("message.remove_from_saved_gifs") : qsTrId("message.save_gif");
            } else {
                root.tip = found.text && found.text.url ? found.text.url : found.embed >= 0 ? found.link : found.tip ?? "";
            }

            if (selecting)
                cursorShape = Qt.IBeamCursor;
            else if (clickable(found) || found.text || (root.list.browsing && found.key !== ""))
                cursorShape = Qt.PointingHandCursor;
            else if (cursor_at(x, y, false))
                cursorShape = Qt.IBeamCursor;
            else
                cursorShape = Qt.ArrowCursor;
        }

        onPressed: mouse => {
            root.forceActiveFocus();
            root.keyboard = false;
            root.refocus = "";

            const pressed = row_at(mouse.x, mouse.y);

            if (pressed && pressed.item.is_entry)
                root.set_focus(pressed.item.key);

            if (mouse.button !== Qt.LeftButton) {
                const cursor = cursor_at(mouse.x, mouse.y, false, true);

                if (!cursor || !root.list.selection_contains(cursor.key, cursor.position))
                    root.list.clear_selection();

                const found = hit_at(mouse.x, mouse.y);

                if (found.key !== "")
                    root.list.request_menu(found.key, found.text && found.text.url ? found.text.url : found.link ?? "", mapToItem(null, mouse.x, mouse.y));

                return;
            }

            root.list.current_key = "";
            selecting = false;
            dragged = false;
            press_point = Qt.point(mouse.x, mouse.y);
            last_point = press_point;

            if (word_time > 0 && Date.now() - word_time <= root.list.double_click_interval && select_unit(mouse.x, mouse.y)) {
                ignore_release = true;
                return;
            }

            if (clickable(hit_at(mouse.x, mouse.y))) {
                root.list.clear_selection();
                return;
            }

            const cursor = cursor_at(mouse.x, mouse.y, false);

            if (!cursor) {
                root.list.clear_selection();
                return;
            }

            const extending = (mouse.modifiers & Qt.ShiftModifier) !== 0;
            root.list.press(cursor.key, cursor.position, extending);
            ignore_release = extending;
            selecting = true;
        }

        onPositionChanged: mouse => {
            if (selecting && (mouse.buttons & Qt.LeftButton)) {
                if (!dragged && Math.abs(mouse.x - press_point.x) + Math.abs(mouse.y - press_point.y) >= root.list.drag_distance)
                    dragged = true;

                if (dragged) {
                    extend(mouse.x, mouse.y);

                    if (mouse.y < 0 || mouse.y >= height)
                        edge_scroller.start();
                }
            }

            hover(mouse.x, mouse.y);
        }

        onReleased: mouse => {
            if (mouse.button !== Qt.LeftButton)
                return;

            const was_dragged = dragged;
            dragged = false;
            selecting = false;
            edge_scroller.stop();

            if (ignore_release) {
                ignore_release = false;
                return;
            }

            if (was_dragged)
                return;

            const found = hit_at(mouse.x, mouse.y);
            const point = mapToItem(null, mouse.x, mouse.y);

            // Browsing, links and spoilers still work; anywhere else on a message chooses it.
            if (root.list.browsing && found.key !== "" && !found.text) {
                root.list.choose(found.key);
                return;
            }

            if (found.reaction >= 0)
                root.list.click_reaction(found.key, found.reaction, point);
            else if (found.reply)
                root.list.click_reply(found.key);
            else if (found.pins)
                root.list.pins_requested();
            else if (found.author) {
                pending_author = found.key;
                pending_point = point;
                author_timer.restart();
            } else if (found.text) {
                if (found.text.spoiler >= 0)
                    root.list.reveal_spoiler(found.key, found.text.spoiler);
                else
                    root.list.open_link(found.text.url, found.text.masked);
            } else if (found.star)
                root.list.toggle_saved_gif(found.key, found.attachment);
            else if (found.attachment >= 0)
                root.list.click_attachment(found.key, found.attachment);
            else if (found.embed >= 0 && found.embed_picture)
                root.list.click_embed_picture(found.key, found.embed);
            else if (found.embed >= 0)
                root.list.open_link(found.link, false);
        }

        onDoubleClicked: mouse => {
            if (mouse.button !== Qt.LeftButton)
                return;

            const found = hit_at(mouse.x, mouse.y);

            if (found.author) {
                author_timer.stop();
                ignore_release = true;
                root.list.open_author(found.key);
                return;
            }

            if (select_unit(mouse.x, mouse.y))
                ignore_release = true;
        }

        onExited: {
            root.hovered_key = "";
            root.hovered_reaction = -1;
            root.hovered_attachment = -1;
            root.hovered_embed = -1;
            root.tip = "";
        }

        Timer {
            id: author_timer

            interval: root.list.double_click_interval
            onTriggered: root.list.click_author(pointer.pending_author, pointer.pending_point)
        }

        // Dragging a selection past the view's edge scrolls it.
        Timer {
            id: edge_scroller

            interval: 25
            repeat: true

            onTriggered: {
                const point = pointer.last_point;
                const distance = point.y < 0 ? point.y : point.y >= pointer.height ? point.y - pointer.height + 1 : 0;

                if (!pointer.selecting || !pointer.dragged || distance === 0) {
                    stop();
                    return;
                }

                const step = Math.min(4 + Math.abs(distance) / 3, 60);
                view.contentY = root.move_to(view.contentY + (distance < 0 ? -step : step));
                pointer.extend(point.x, point.y);
            }
        }

        ToolTip {
            visible: root.tip !== "" && !pointer.pressed
            text: root.tip
            x: Math.max(0, Math.min(pointer.mouseX - implicitWidth / 2, pointer.width - implicitWidth))
            y: pointer.mouseY - implicitHeight - Theme.space_3
        }
    }

    Keys.onPressed: event => {
        const page = Math.max(line, view.height - line * 2);
        const plain = (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) === 0;

        // Tab goes through the messages and their controls, then to the next item.
        if ((event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
            event.accepted = list.tab(event.key === Qt.Key_Tab && !(event.modifiers & Qt.ShiftModifier));
            return;
        }

        if (event.matches(StandardKey.Copy)) {
            list.copy();
        } else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers === Qt.ShiftModifier)) {
            open_menu();
        } else if (!plain) {
            return;
        } else if (event.key === Qt.Key_Escape && control >= 0) {
            control = -1;
            show_focus();
        } else if (event.key === Qt.Key_Escape && list.has_selection) {
            list.clear_selection();
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            if (!activate())
                return;
        } else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
            if (!adjust(event.key === Qt.Key_Left ? -1 : 1))
                return;
        } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
            keyboard = true;
            step(event.key === Qt.Key_Up ? -1 : 1);
        } else if (event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) {
            keyboard = true;
            refocus = "center";
            scroll_by(event.key === Qt.Key_PageUp ? -page : page, true);
        } else if (event.key === Qt.Key_Home) {
            keyboard = true;
            refocus = "first";
            scroll_by(view.originY - view.contentY, true);
        } else if (event.key === Qt.Key_End) {
            keyboard = true;
            refocus = "last";
            scroll_by(view.originY + view.contentHeight - view.height - view.contentY, true);
        } else {
            return;
        }

        event.accepted = true;
    }
}
