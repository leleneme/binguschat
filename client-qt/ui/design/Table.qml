// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T

// Rows of text in columns under a header, one of them chosen. `columns` lists { title, role, weight }:
// the width is shared by weight, and each cell shows its row's `role`. A row whose `strong_role` is
// true is strong. The table scrolls when there are more rows than `visible_rows`. It reports the
// row clicked in `selected`; the view says which one is `current_index`.
Rectangle {
    id: table

    property var columns: []
    property var rows: []
    property string strong_role
    property int current_index: -1
    property int visible_rows: 6

    readonly property real total_weight: columns.reduce((sum, column) => sum + column.weight, 0)
    readonly property real cell_width: width - Theme.space_3 * 2

    signal selected(int index)

    implicitWidth: 360
    implicitHeight: Theme.row_height * (visible_rows + 1) + Theme.border_width
    radius: Theme.radius_small
    color: "transparent"
    border.width: Theme.border_width
    border.color: Theme.border

    Row {
        id: titles

        x: Theme.space_3
        height: Theme.row_height

        Repeater {
            model: table.columns

            Label {
                required property var modelData

                width: table.cell_width * modelData.weight / table.total_weight
                height: titles.height
                verticalAlignment: Text.AlignVCenter
                text: modelData.title
                size: "small"
                strong: true
                quiet: true
            }
        }
    }

    Divider {
        y: titles.height
        width: parent.width
    }

    ListView {
        id: list

        // Nothing is drawn as a highlight; without this its empty item glides after the current row.
        highlightFollowsCurrentItem: false

        y: titles.height + Theme.border_width
        width: parent.width
        height: parent.height - y - Theme.border_width
        clip: true
        model: table.rows

        T.ScrollBar.vertical: ScrollBar { }

        delegate: T.ItemDelegate {
            id: row

            required property var modelData
            required property int index

            readonly property bool chosen: table.current_index === index

            width: ListView.view.width
            height: Theme.row_height
            leftPadding: Theme.space_3
            rightPadding: Theme.space_3
            hoverEnabled: true
            focusPolicy: Qt.TabFocus
            onClicked: table.selected(index)

            contentItem: Row {
                Repeater {
                    model: table.columns

                    Label {
                        id: cell

                        required property var modelData

                        width: table.cell_width * modelData.weight / table.total_weight
                        height: row.height
                        verticalAlignment: Text.AlignVCenter
                        text: row.modelData[modelData.role]
                        strong: table.strong_role !== "" && row.modelData[table.strong_role] === true
                    }
                }
            }

            background: Rectangle {
                radius: Theme.radius_small
                color: row.chosen ? Theme.chosen : "transparent"

                Tint {
                    radius: parent.radius
                    hovered: row.hovered && !row.chosen
                    pressed: row.down
                }

                FocusRing {
                    visible: row.visualFocus
                    control_radius: parent.radius
                }
            }
        }
    }
}
