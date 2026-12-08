// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Binguschat
import Binguschat.Design

// The open channel's messages, newest at the bottom. Text is selected across messages by dragging,
// a word by double-clicking and its block by clicking once more. The view stays at the bottom while
// the user is there, keeps the first visible message in place when rows change above it, and asks
// for more history as either end comes near.
Rectangle {
    id: root

    required property MessageList list

    // How close to either end before more history is asked for.
    readonly property int page_margin: 300

    readonly property int text_left: Theme.space_4 + Theme.avatar + Theme.space_3

    // The user is at the bottom: new messages keep them there.
    property bool stick: true

    // The view is being moved by the stage, not the user.
    property bool adjusting: false

    // What the pointer is over, for the rows to show.
    property string hovered_key
    property int hovered_reaction: -1
    property string tip

    // The first visible message and its place, kept while rows change.
    property string anchor_key
    property real anchor_offset

    color: Theme.surface
    focus: true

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

    function at_end() {
        return view.contentY + view.height >= view.originY + view.contentHeight - 4;
    }

    function check_ends() {
        if (view.contentY - view.originY < page_margin)
            list.near_top();

        if (view.originY + view.contentHeight - view.contentY - view.height < page_margin)
            list.near_bottom();
    }

    function to_end() {
        adjusting = true;
        view.positionViewAtEnd();
        adjusting = false;
        stick = true;
        Qt.callLater(check_ends);
    }

    function keep_bottom() {
        if (stick && !adjusting)
            to_end();
    }

    Connections {
        target: root.list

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
                    break;
                }
            }
        }

        function onReplaced(reveal, follow) {
            if (reveal !== "")
                return;

            if (root.stick && follow) {
                root.to_end();
                return;
            }

            const index = root.anchor_key === "" ? -1 : root.list.index_of(root.anchor_key);

            if (index >= 0) {
                root.adjusting = true;
                view.positionViewAtIndex(index, ListView.Beginning);
                view.contentY -= root.anchor_offset;
                root.adjusting = false;
            }

            root.stick = root.at_end();
            Qt.callLater(root.check_ends);
        }

        function onReveal_requested(key, center) {
            const index = root.list.index_of(key);

            if (index < 0)
                return;

            root.adjusting = true;
            view.positionViewAtIndex(index, center ? ListView.Center : ListView.Contain);
            root.adjusting = false;
            root.stick = !center && root.at_end();
            Qt.callLater(root.check_ends);
        }

        function onBottom_requested() {
            root.to_end();
        }
    }

    ListView {
        id: view

        anchors.fill: parent
        model: root.list.model
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 800

        delegate: MessageItem {
            list: root.list
            stage: root
        }

        T.ScrollBar.vertical: ScrollBar {
            id: bar
        }

        onContentYChanged: {
            if (root.adjusting)
                return;

            root.stick = root.at_end();
            root.check_ends();
        }

        onHeightChanged: root.keep_bottom()
        onContentHeightChanged: root.keep_bottom()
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
        anchors.rightMargin: bar.width
        hoverEnabled: true
        preventStealing: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton

        function row_at(x, y) {
            const item = view.itemAt(x + view.contentX, y + view.contentY) as MessageItem;
            return item ? { item: item, point: item.mapFromItem(pointer, x, y) } : null;
        }

        function hit_at(x, y) {
            const found = row_at(x, y);
            return found ? found.item.hit(found.point) : { key: "", author: false, reply: false, pins: false, reaction: -1, attachment: -1, text: null };
        }

        function clickable(found) {
            return found.author || found.reply || found.pins || found.reaction >= 0 || found.attachment >= 0;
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

            if (found.reaction >= 0) {
                const item = row_at(x, y).item;
                root.tip = found.reaction < item.reactions.length ? item.reactions[found.reaction].tip : qsTr("Add Reaction");
            } else {
                root.tip = found.text && found.text.url ? found.text.url : "";
            }

            if (selecting)
                cursorShape = Qt.IBeamCursor;
            else if (clickable(found) || found.text)
                cursorShape = Qt.PointingHandCursor;
            else if (cursor_at(x, y, false))
                cursorShape = Qt.IBeamCursor;
            else
                cursorShape = Qt.ArrowCursor;
        }

        onPressed: mouse => {
            root.forceActiveFocus();

            if (mouse.button !== Qt.LeftButton) {
                const cursor = cursor_at(mouse.x, mouse.y, false, true);

                if (!cursor || !root.list.selection_contains(cursor.key, cursor.position))
                    root.list.clear_selection();

                const found = hit_at(mouse.x, mouse.y);

                if (found.key !== "")
                    root.list.request_menu(found.key, found.text && found.text.url ? found.text.url : "", Qt.point(mouse.x, mouse.y));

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
                        scroller.start();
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
            scroller.stop();

            if (ignore_release) {
                ignore_release = false;
                return;
            }

            if (was_dragged)
                return;

            const found = hit_at(mouse.x, mouse.y);
            const point = Qt.point(mouse.x, mouse.y);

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
            } else if (found.attachment >= 0)
                root.list.click_attachment(found.key, found.attachment);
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
            root.tip = "";
        }

        Timer {
            id: author_timer

            interval: root.list.double_click_interval
            onTriggered: root.list.click_author(pointer.pending_author, pointer.pending_point)
        }

        // Dragging a selection past the view's edge scrolls it.
        Timer {
            id: scroller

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
                const top = view.originY;
                const bottom = Math.max(top, view.originY + view.contentHeight - view.height);

                view.contentY = Math.max(top, Math.min(bottom, view.contentY + (distance < 0 ? -step : step)));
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
        if (event.matches(StandardKey.Copy)) {
            root.list.copy();
            event.accepted = true;
        } else if (event.key === Qt.Key_Escape && root.list.has_selection) {
            root.list.clear_selection();
            event.accepted = true;
        }
    }
}
