// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

// A list of actions that opens over the view, of MenuItems and MenuSeparators.
T.Menu {
    id: menu

    implicitWidth: Math.max(180, contentItem.implicitWidth + leftPadding + rightPadding)
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    padding: Theme.space_1
    margins: Theme.space_2
    overlap: 1

    delegate: MenuItem { }

    contentItem: ListView {
        // Nothing is drawn as a highlight; without this its empty item glides after the current row.
        highlightFollowsCurrentItem: false

        // As wide as the widest item.
        implicitWidth: {
            let widest = 0;

            for (let index = 0; index < menu.count; ++index) {
                const entry = menu.itemAt(index);

                if (entry)
                    widest = Math.max(widest, entry.implicitWidth);
            }

            return widest;
        }
        implicitHeight: contentHeight
        model: menu.contentModel
        interactive: contentHeight > height
        clip: true
        currentIndex: menu.currentIndex
    }

    background: FloatingSurface {
        radius: Theme.radius_small + Theme.space_1
    }
}
