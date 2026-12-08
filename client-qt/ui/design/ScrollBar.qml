// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// A thin bar that shows while scrolling or under the pointer, and widens to be grabbed. Its width
// stays the same, so it can take space of its own beside what it scrolls. With the AlwaysOn policy
// it shows faded at rest.
T.ScrollBar {
    id: bar

    readonly property int thickness: hovered || pressed ? 10 : 6

    implicitWidth: vertical ? 10 + padding * 2 : 100
    implicitHeight: vertical ? 100 : 10 + padding * 2
    padding: 2
    hoverEnabled: true
    minimumSize: 0.1
    visible: policy !== T.ScrollBar.AlwaysOff && size < 1

    contentItem: Item {
        Rectangle {
            x: bar.vertical ? parent.width - width : 0
            y: bar.vertical ? 0 : parent.height - height
            width: bar.vertical ? bar.thickness : parent.width
            height: bar.vertical ? parent.height : bar.thickness
            radius: bar.thickness / 2
            color: Theme.text
            opacity: bar.pressed ? 0.5 : bar.hovered ? 0.4 : bar.active || bar.policy === T.ScrollBar.AlwaysOn ? 0.25 : 0

            Behavior on width {
                NumberAnimation { duration: Theme.quick }
            }

            Behavior on height {
                NumberAnimation { duration: Theme.quick }
            }

            Behavior on opacity {
                NumberAnimation { duration: Theme.quick }
            }
        }
    }
}
