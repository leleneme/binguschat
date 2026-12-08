// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import Binguschat

// A voice channel: its tiles, laid out as large as they fit, and its buttons below. A pinned tile
// takes the room, with the others in a strip under it.
Rectangle {
    id: stage

    required property CallScene scene

    readonly property int gap: Theme.space_2
    readonly property var keys: scene.tiles.keys
    // Each tile's place by key, and the arrangement: which tiles there are and which is pinned. Tiles
    // glide when the arrangement changes, and follow the stage's size at once otherwise.
    readonly property var layout: arrange(keys, scene.pinned, area.width, area.height)

    color: Theme.surface

    // `count` 16:9 rectangles in the area, centered, in the column count that makes them largest.
    function fit(count, left, top, width, height) {
        let columns = 1
        let best = 0

        for (let candidate = 1; candidate <= count; ++candidate) {
            const rows = Math.ceil(count / candidate)
            const by_width = (width - (candidate - 1) * gap) / candidate
            const by_height = (height - (rows - 1) * gap) / rows * 16 / 9
            const fitted = Math.min(by_width, by_height)

            if (fitted > best) {
                best = fitted
                columns = candidate
            }
        }

        const tile_width = Math.floor(best)
        const tile_height = Math.floor(tile_width * 9 / 16)
        const rows = Math.ceil(count / columns)
        const first = top + (height - (rows * tile_height + (rows - 1) * gap)) / 2
        const places = []

        for (let index = 0; index < count; ++index) {
            const row = Math.floor(index / columns)
            const column = index % columns
            const in_row = Math.min(columns, count - row * columns)
            const start = left + (width - (in_row * tile_width + (in_row - 1) * gap)) / 2

            places.push(Qt.rect(Math.round(start + column * (tile_width + gap)), Math.round(first + row * (tile_height + gap)), tile_width, tile_height))
        }

        return places
    }

    function arrange(keys, pinned_key, width, height) {
        const pinned = keys.indexOf(pinned_key)
        const places = {}
        let list = []

        if (width <= 0 || height <= 0) {
            list = []
        } else if (pinned < 0 || keys.length < 2) {
            list = fit(keys.length, 0, 0, width, height)
        } else {
            const strip = Math.max(90, Math.min(220, height / 4))
            const large = fit(1, 0, 0, width, height - strip - gap)[0]
            const others = fit(keys.length - 1, 0, height - strip, width, strip)

            list = keys.map((key, index) => index === pinned ? large : others[index < pinned ? index : index - 1])
        }

        keys.forEach((key, index) => places[key] = list[index] ?? Qt.rect(0, 0, 0, 0))

        return { places: places, arrangement: keys.join("\n") + "\n" + (pinned < 0 ? "" : pinned_key) }
    }

    Item {
        id: area

        anchors.fill: parent
        anchors.margins: Theme.space_4
        anchors.bottomMargin: dock.height + Theme.space_4 * 2

        Repeater {
            model: stage.scene.tiles

            delegate: CallTile {
                scene: stage.scene
                layout: stage.layout
            }
        }
    }

    Column {
        anchors.centerIn: area
        visible: stage.keys.length === 0
        spacing: Theme.space_1

        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            strong: true
            font.pixelSize: Theme.text_title
            text: stage.scene.channel_name
        }

        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            color: Theme.text_quiet
            text: qsTr("No one is here yet.")
        }
    }

    CallDock {
        id: dock

        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.space_4
        scene: stage.scene
    }
}
