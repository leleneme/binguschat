// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T

// One choice from a list that drops down. The model is a list of strings, or of objects with the
// text in `textRole`.
T.ComboBox {
    id: combo

    implicitWidth: 200
    implicitHeight: Theme.control_medium
    leftPadding: Theme.space_3
    rightPadding: Theme.space_2 + Theme.icon_small + Theme.space_2
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    opacity: enabled ? 1 : Theme.unavailable_opacity

    // The chosen entry is checked rather than filled, so the pointer's row stays the one lit.
    delegate: ListRow {
        id: entry

        required property var modelData
        required property int index

        width: ListView.view ? ListView.view.width : implicitWidth
        rightPadding: Theme.space_2 + Theme.icon_small + Theme.space_2
        text: combo.textRole !== "" ? modelData[combo.textRole] : modelData
        strong: combo.currentIndex === index
        highlighted: combo.highlightedIndex === index

        Icon {
            anchors.right: parent.right
            anchors.rightMargin: Theme.space_2
            anchors.verticalCenter: parent.verticalCenter
            visible: combo.currentIndex === entry.index
            name: "check"
            size: Theme.icon_small
            color: Theme.accent
        }
    }

    contentItem: Label {
        verticalAlignment: Text.AlignVCenter
        text: combo.displayText
    }

    indicator: Icon {
        x: combo.width - width - Theme.space_3
        y: (combo.height - height) / 2
        name: "chevron-down"
        size: Theme.icon_small
        color: combo.hovered || combo.popup.visible ? Theme.text : Theme.text_quiet
        rotation: combo.popup.visible ? 180 : 0

        Behavior on rotation {
            NumberAnimation { duration: Theme.glide; easing.type: Theme.easing }
        }
    }

    background: Rectangle {
        radius: Theme.radius_small
        color: Theme.surface_raised
        border.width: Theme.border_width
        border.color: combo.popup.visible ? Theme.accent : Theme.border_strong

        Tint {
            radius: parent.radius
            hovered: combo.hovered
            pressed: combo.pressed
        }

        FocusRing {
            visible: combo.visualFocus
            control_radius: parent.radius
        }
    }

    popup: T.Popup {
        y: combo.height + Theme.space_1
        width: combo.width
        implicitHeight: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, 320)
        padding: Theme.space_1
        transformOrigin: T.Popup.Top

        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.quick }
            NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Theme.quick; easing.type: Theme.easing }
        }

        exit: Transition {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.quick }
        }

        contentItem: ListView {
            implicitHeight: contentHeight
            model: combo.delegateModel
            currentIndex: combo.highlightedIndex
            clip: true

            T.ScrollBar.vertical: ScrollBar { }
        }

        background: FloatingSurface {
            radius: Theme.radius_small + Theme.space_1
        }
    }
}
