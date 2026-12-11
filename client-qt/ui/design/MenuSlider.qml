// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick

// A value to drag in a Menu, in percent, with its label and the value above it. It leaves the menu open.
Item {
    id: entry

    property string text
    property real value: 100
    property real from: 0
    property real to: 200

    signal moved(int value)

    implicitWidth: 240
    implicitHeight: Theme.row_height + slider.implicitHeight

    Label {
        anchors.left: parent.left
        anchors.leftMargin: Theme.space_2
        anchors.top: parent.top
        height: Theme.row_height
        verticalAlignment: Text.AlignVCenter
        text: entry.text.replace(/&(.)/g, "$1")
    }

    Label {
        anchors.right: parent.right
        anchors.rightMargin: Theme.space_3
        anchors.top: parent.top
        height: Theme.row_height
        verticalAlignment: Text.AlignVCenter
        text: Math.round(slider.value) + "%"
        quiet: true
    }

    Slider {
        id: slider

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: Theme.space_2
        anchors.rightMargin: Theme.space_2
        from: entry.from
        to: entry.to
        stepSize: 1
        value: entry.value
        onMoved: entry.moved(Math.round(value))
    }
}
