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

    delegate: ListRow {
        required property var modelData
        required property int index

        width: ListView.view ? ListView.view.width : implicitWidth
        text: combo.textRole !== "" ? modelData[combo.textRole] : modelData
        selected: combo.currentIndex === index
        highlighted: combo.highlightedIndex === index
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
        color: Theme.text_quiet
    }

    background: Rectangle {
        radius: Theme.radius_small
        color: Theme.surface_raised
        border.width: Theme.border_width
        border.color: Theme.border_strong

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
