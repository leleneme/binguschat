// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// An action in a Menu, with an icon before it if given. A `destructive` one is in the danger color.
T.MenuItem {
    id: item

    property string icon_name
    property bool destructive: false

    readonly property color ink: destructive ? Theme.danger : Theme.text

    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    implicitHeight: Theme.row_height
    leftPadding: Theme.space_2
    rightPadding: Theme.space_3
    spacing: Theme.space_2
    opacity: enabled ? 1 : Theme.unavailable_opacity

    contentItem: Row {
        spacing: item.spacing

        Item {
            anchors.verticalCenter: parent.verticalCenter
            visible: item.icon_name !== "" || item.checkable
            width: Theme.icon_small
            height: Theme.icon_small

            Icon {
                visible: item.checkable ? item.checked : true
                name: item.checkable ? "check" : item.icon_name
                size: Theme.icon_small
                color: item.ink
            }
        }

        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: item.text
            color: item.ink
        }
    }

    background: Rectangle {
        radius: Theme.radius_small
        color: item.highlighted ? Theme.chosen : "transparent"
    }
}
