// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T

// A round button with only an icon; the tip names what it does. Variants: plain, alert (something is
// off, like a muted microphone), danger (ending something) and overlay (over video). Sizes: small,
// medium and large. One that is not `available` still shows its tip, which should then say why,
// and ignores clicks: use `activated`, not `clicked`.
T.AbstractButton {
    id: button

    property string icon_name
    property string variant: "plain"
    property string size: "medium"
    property bool selected: false
    property string tip
    property bool available: true

    readonly property color ink: variant === "alert" ? Theme.alert
        : variant === "danger" ? Theme.on_danger
        : variant === "overlay" ? Theme.on_scrim
        : Theme.text

    readonly property color fill: variant === "danger" ? Theme.danger
        : variant === "alert" ? Qt.alpha(Theme.alert, 0.14)
        : selected ? Qt.alpha(ink, 0.12)
        : "transparent"

    signal activated

    implicitWidth: implicitHeight
    implicitHeight: size === "small" ? Theme.control_small : size === "large" ? Theme.control_large : Theme.control_medium
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    opacity: available ? 1 : Theme.unavailable_opacity

    Accessible.name: tip

    onClicked: {
        if (available) {
            activated()
        }
    }

    background: Rectangle {
        radius: height / 2
        color: button.fill

        Tint {
            radius: parent.radius
            ink: button.ink
            hovered: button.available && button.hovered
            pressed: button.available && button.down
        }

        FocusRing {
            visible: button.visualFocus
            control_radius: parent.radius
        }
    }

    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            name: button.icon_name
            size: button.size === "small" ? Theme.icon_small : Theme.icon_medium
            color: button.ink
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
