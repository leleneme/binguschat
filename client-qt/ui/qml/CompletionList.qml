// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import Binguschat
import Binguschat.Design

// The keys stay with the composer: Up and Down move, Enter or Tab picks, Escape closes.
Item {
    id: list

    required property ComposeBox box

    // A gap under it, over the field.
    implicitHeight: column.implicitHeight + 3 * Theme.space_1

    FloatingSurface {
        anchors.fill: parent
        anchors.bottomMargin: Theme.space_1
        radius: Theme.radius_small
    }

    Column {
        id: column

        x: Theme.space_1
        y: Theme.space_1
        width: list.width - 2 * Theme.space_1

        SectionLabel {
            width: parent.width
            leftPadding: Theme.space_2
            topPadding: Theme.space_1
            bottomPadding: Theme.space_1
            text: list.box.completion_caption
        }

        Repeater {
            model: list.box.completions

            delegate: Item {
                id: row

                required property var modelData
                required property int index

                readonly property bool current: index === list.box.completion_current

                width: column.width
                height: Theme.row_height

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radius_small
                    color: row.current ? Theme.chosen : "transparent"
                }

                Avatar {
                    id: avatar

                    x: Theme.space_2
                    anchors.verticalCenter: parent.verticalCenter
                    visible: row.modelData.avatar !== ""
                    size: Theme.icon_medium
                    source: row.modelData.avatar
                }

                Image {
                    x: Theme.space_2
                    anchors.verticalCenter: parent.verticalCenter
                    visible: row.modelData.picture !== "" && !row.modelData.animated
                    width: Theme.icon_medium
                    height: Theme.icon_medium
                    sourceSize.width: Theme.icon_medium
                    sourceSize.height: Theme.icon_medium
                    source: row.modelData.animated ? "" : row.modelData.picture
                }

                AnimatedEmoji {
                    x: Theme.space_2
                    anchors.verticalCenter: parent.verticalCenter
                    visible: row.modelData.picture !== "" && row.modelData.animated
                    width: Theme.icon_medium
                    height: Theme.icon_medium
                    source: row.modelData.animated ? row.modelData.picture : ""
                }

                Label {
                    id: name

                    x: Theme.space_2 + Theme.icon_medium + Theme.space_2
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, parent.width - x - Theme.space_2)
                    text: row.modelData.label
                }

                Label {
                    anchors.left: name.right
                    anchors.leftMargin: Theme.space_2
                    anchors.right: parent.right
                    anchors.rightMargin: Theme.space_2
                    anchors.verticalCenter: parent.verticalCenter
                    quiet: true
                    size: "small"
                    text: row.modelData.detail
                }

                HoverHandler {
                    onHoveredChanged: {
                        if (hovered) {
                            list.box.point_completion(row.index)
                        }
                    }
                }

                TapHandler {
                    onTapped: list.box.pick_completion(row.index)
                }
            }
        }
    }
}
