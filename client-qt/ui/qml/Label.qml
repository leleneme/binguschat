// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick

// Text in one of the theme's sizes, regular or strong.
Text {
    property bool strong: false

    color: Theme.text
    elide: Text.ElideRight
    renderType: Text.NativeRendering
    font.pixelSize: Theme.text_body
    font.weight: strong ? Font.DemiBold : Font.Normal

    // Adwaita Sans is one variable font: Qt draws named weights with its regular outlines.
    font.variableAxes: ({ "wght": strong ? 600 : 400 })
}
