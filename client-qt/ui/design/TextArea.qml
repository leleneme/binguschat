// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// Several lines of text to type; it grows with them.
T.TextArea {
    id: area

    property bool invalid: false

    implicitWidth: 240
    implicitHeight: Math.max(Theme.control_medium, contentHeight + topPadding + bottomPadding)
    padding: Theme.space_3
    topPadding: Theme.space_2
    bottomPadding: Theme.space_2
    wrapMode: TextEdit.Wrap
    hoverEnabled: true

    color: Theme.text
    placeholderTextColor: Theme.text_quiet
    selectionColor: Theme.accent
    selectedTextColor: Theme.on_accent
    renderType: Text.NativeRendering
    font.pixelSize: Theme.text_body

    // The templates draw no placeholder of their own.
    Label {
        x: area.leftPadding
        y: area.topPadding
        width: area.width - area.leftPadding - area.rightPadding
        height: area.height - area.topPadding - area.bottomPadding
        visible: area.length === 0 && area.preeditText === ""
        verticalAlignment: Text.AlignTop
        text: area.placeholderText
        color: area.placeholderTextColor
        font: area.font
    }

    background: FieldBackground {
        focused: area.activeFocus
        hovered: area.hovered
        invalid: area.invalid
    }
}
