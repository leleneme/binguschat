// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick

// Sizes: small, body, heading or title. Plain text only: text people write never becomes markup.
Text {
    property string size: "body"
    property bool strong: false
    property bool quiet: false

    color: quiet ? Theme.text_quiet : Theme.text
    textFormat: Text.PlainText
    elide: Text.ElideRight
    renderType: Text.NativeRendering
    font.pixelSize: size === "small" ? Theme.text_small
        : size === "heading" ? Theme.text_heading
        : size === "title" ? Theme.text_title
        : Theme.text_body
    font.weight: strong ? Font.DemiBold : Font.Normal

    // Adwaita Sans is one variable font: Qt draws named weights with its regular outlines.
    font.variableAxes: ({ "wght": strong ? 600 : 400 })
}
