// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T

// A button with a label, and an icon before it if given. Variants: primary (the view's main action;
// one per view), secondary, quiet and danger. Sizes: small, medium and large. Like IconButton, one
// that is not `available` explains itself in its tip: use `activated`, not `clicked`.
T.Button {
    id: button

    property string icon_name
    property string variant: "secondary"
    property string size: "medium"
    property string tip
    property bool available: true

    readonly property color ink: variant === "primary" ? Theme.on_accent
        : variant === "danger" ? Theme.on_danger
        : Theme.text

    signal activated

    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    implicitHeight: size === "small" ? Theme.control_small : size === "large" ? Theme.control_large : Theme.control_medium
    leftPadding: size === "small" ? Theme.space_3 : Theme.space_4
    rightPadding: leftPadding
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    opacity: available ? 1 : Theme.unavailable_opacity

    onClicked: {
        if (available) {
            activated()
        }
    }

    // Centered when the button is stretched wider than its label.
    contentItem: Item {
        implicitWidth: label_row.implicitWidth
        implicitHeight: label_row.implicitHeight

        Row {
            id: label_row

            anchors.centerIn: parent
            spacing: Theme.space_2

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                visible: button.icon_name !== ""
                name: button.icon_name
                size: Theme.icon_small
                color: button.ink
            }

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: button.text
                strong: true
                size: button.size === "small" ? "small" : "body"
                color: button.ink
            }
        }
    }

    background: Rectangle {
        radius: height / 2
        color: button.variant === "primary" ? Theme.accent
            : button.variant === "danger" ? Theme.danger
            : button.variant === "secondary" ? Theme.surface_raised
            : "transparent"
        border.width: button.variant === "secondary" ? Theme.border_width : 0
        border.color: Theme.border_strong

        Tint {
            radius: parent.radius
            ink: button.variant === "primary" || button.variant === "danger" ? "white" : Theme.text
            hovered: button.available && button.hovered
            pressed: button.available && button.down
        }

        FocusRing {
            visible: button.visualFocus
            control_radius: parent.radius
        }
    }

    Loader {
        active: button.hovered && button.tip !== ""

        sourceComponent: ToolTip {
            parent: button
            visible: true
            text: button.tip
        }
    }
}
