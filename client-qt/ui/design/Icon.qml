// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Window

// A Feather icon, by name, in one color.
Image {
    id: icon

    property string name
    property int size: Theme.icon_medium
    property color color: Theme.text

    width: size
    height: size
    smooth: true
    source: name === "" ? "" : "image://icon/" + name + "?color=" + encodeURIComponent(color.toString())
    sourceSize: Qt.size(size * Screen.devicePixelRatio, size * Screen.devicePixelRatio)
}
