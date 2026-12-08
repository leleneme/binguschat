// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// A question or a small task over the view, which waits for an answer. Its buttons go in the
// footer, the main one last.
T.Dialog {
    id: dialog

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    padding: Theme.space_5
    topPadding: Theme.space_3
    implicitWidth: Math.max(implicitBackgroundWidth, implicitContentWidth + leftPadding + rightPadding, implicitHeaderWidth, implicitFooterWidth)
    implicitHeight: implicitContentHeight + topPadding + bottomPadding + (header && header.visible ? implicitHeaderHeight : 0) + (footer && footer.visible ? implicitFooterHeight : 0)

    header: Label {
        visible: dialog.title !== ""
        topPadding: Theme.space_5
        leftPadding: Theme.space_5
        rightPadding: Theme.space_5
        text: dialog.title
        size: "heading"
        strong: true
    }

    background: FloatingSurface { }

    T.Overlay.modal: Rectangle {
        color: Theme.backdrop

        Behavior on opacity {
            NumberAnimation { duration: Theme.quick }
        }
    }

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.quick }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Theme.quick; easing.type: Theme.easing }
    }

    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.quick }
    }
}
