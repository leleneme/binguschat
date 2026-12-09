// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Window
import Binguschat
import Binguschat.Design

// One person in a call: their camera, or their avatar while it is off. Or the screen they share,
// which shows only once watched. It glides to its new place when the tiles change or one is pinned.
Item {
    id: tile

    required property CallScene scene
    // CallStage's layout: { places, arrangement }.
    required property var layout

    required property string key
    required property string member_id
    required property bool screen
    required property string name
    required property string avatar
    required property bool muted
    required property bool speaking
    required property int screen_state
    required property bool video
    required property bool mirrored
    required property real volume
    required property bool sound_muted

    readonly property bool prompted: screen_state === CallTiles.OFFERED || screen_state === CallTiles.ELSEWHERE

    // Small tiles, in the strip below a pinned one, keep only the prompt's button.
    readonly property bool compact: height < 150

    property string arrangement

    onLayoutChanged: {
        const place = layout.places[key] ?? Qt.rect(0, 0, 0, 0)
        glide.stop()

        // A tile new to the stage, or a stage resized, takes its place at once.
        if (arrangement !== "" && arrangement !== layout.arrangement && width > 0) {
            glide_x.to = place.x
            glide_y.to = place.y
            glide_width.to = place.width
            glide_height.to = place.height
            glide.start()
        } else {
            x = place.x
            y = place.y
            width = place.width
            height = place.height
        }

        arrangement = layout.arrangement
    }

    Component.onCompleted: layoutChanged()

    ParallelAnimation {
        id: glide

        NumberAnimation { id: glide_x; target: tile; property: "x"; duration: Theme.glide; easing.type: Theme.easing }
        NumberAnimation { id: glide_y; target: tile; property: "y"; duration: Theme.glide; easing.type: Theme.easing }
        NumberAnimation { id: glide_width; target: tile; property: "width"; duration: Theme.glide; easing.type: Theme.easing }
        NumberAnimation { id: glide_height; target: tile; property: "height"; duration: Theme.glide; easing.type: Theme.easing }
    }

    onWidthChanged: scene.tile_resized(key, width * Screen.devicePixelRatio)

    // Below everything else, so the buttons on the tile take their own clicks.
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: tile.scene.click(tile.key)
    }

    HoverHandler {
        id: hover
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.radius_large
        color: Theme.tile
    }

    Image {
        readonly property real side: Math.max(24, Math.min(112, tile.height * (tile.prompted ? 0.28 : 0.4)))

        visible: !tile.video && !(tile.prompted && tile.compact)
        width: side
        height: side
        x: (tile.width - side) / 2
        y: tile.prompted ? tile.height / 2 - Theme.space_2 - side : (tile.height - side) / 2
        smooth: true
        source: tile.avatar
        sourceSize: Qt.size(112 * Screen.devicePixelRatio, 112 * Screen.devicePixelRatio)
    }

    VideoItem {
        id: video

        anchors.fill: parent
        visible: tile.video
        radius: Theme.radius_large
        mirrored: tile.mirrored

        Component.onCompleted: tile.scene.attach_video(tile.key, video)
        Component.onDestruction: tile.scene.detach_video(tile.key, video)
    }

    Column {
        visible: tile.prompted
        anchors.horizontalCenter: parent.horizontalCenter
        y: tile.compact ? (tile.height - height) / 2 - Theme.space_2 : tile.height / 2 + Theme.space_1
        spacing: Theme.space_2

        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: !tile.compact
            quiet: true
            text: tile.screen_state === CallTiles.OFFERED ? qsTr("Sharing their screen") : qsTr("Watching in another window")
        }

        Button {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: tile.screen_state === CallTiles.OFFERED
            variant: "primary"
            text: qsTr("Watch Stream")
            onActivated: tile.scene.watch_screen(tile.member_id)
        }
    }

    Rectangle {
        id: badge

        readonly property int icon_room: tile.muted ? 14 + Theme.space_1 : 0

        x: Theme.space_2
        y: tile.height - height - Theme.space_2
        width: Math.min(icon_room + name.implicitWidth + Theme.space_2 * 2, tile.width - Theme.space_4)
        height: 24
        radius: Theme.radius_small
        color: Theme.scrim

        Row {
            anchors.verticalCenter: parent.verticalCenter
            x: Theme.space_2
            spacing: Theme.space_1

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                visible: tile.muted
                name: "mic-off"
                size: 14
                color: Theme.on_scrim
            }

            Label {
                id: name

                anchors.verticalCenter: parent.verticalCenter
                width: badge.width - badge.icon_room - Theme.space_2 * 2
                color: Theme.on_scrim
                size: "small"
                text: tile.name
            }
        }
    }

    ScreenControls {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.space_2
        visible: opacity > 0
        opacity: hover.hovered && tile.screen_state === CallTiles.WATCHED ? 1 : 0
        volume: tile.volume
        sound_muted: tile.sound_muted

        onSound_toggled: tile.scene.toggle_screen_sound(tile.member_id)
        onVolume_moved: volume => tile.scene.set_screen_volume(tile.member_id, volume)
        onPop_out_requested: tile.scene.pop_out(tile.member_id, false)
        onFull_screen_requested: tile.scene.pop_out(tile.member_id, true)
        onStop_requested: tile.scene.stop_watching(tile.member_id)

        Behavior on opacity {
            NumberAnimation { duration: Theme.quick }
        }
    }

    // Outside the tile, in the gap around it, so it never covers the picture.
    Rectangle {
        anchors.fill: parent
        anchors.margins: -3
        radius: Theme.radius_large + 3
        color: "transparent"
        border.width: 2
        border.color: Theme.speaking
        opacity: tile.speaking ? 1 : 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.quick }
        }
    }
}
