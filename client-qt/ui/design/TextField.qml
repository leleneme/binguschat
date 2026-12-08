// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// One line of text to type.
T.TextField {
    id: field

    property bool invalid: false

    implicitWidth: 240
    implicitHeight: Theme.control_medium
    leftPadding: Theme.space_3
    rightPadding: Theme.space_3
    verticalAlignment: TextInput.AlignVCenter
    hoverEnabled: true

    color: Theme.text
    placeholderTextColor: Theme.text_quiet
    selectionColor: Theme.accent
    selectedTextColor: Theme.on_accent
    renderType: Text.NativeRendering
    font.pixelSize: Theme.text_body

    // The templates draw no placeholder of their own.
    Label {
        x: field.leftPadding
        y: field.topPadding
        width: field.width - field.leftPadding - field.rightPadding
        height: field.height - field.topPadding - field.bottomPadding
        visible: field.length === 0 && field.preeditText === ""
        verticalAlignment: Text.AlignVCenter
        text: field.placeholderText
        color: field.placeholderTextColor
        font: field.font
    }

    background: FieldBackground {
        focused: field.activeFocus
        hovered: field.hovered
        invalid: field.invalid
    }
}
