// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Templates as T

T.MenuSeparator {
    implicitWidth: 180
    implicitHeight: Theme.border_width + topPadding + bottomPadding
    topPadding: Theme.space_1
    bottomPadding: Theme.space_1
    leftPadding: Theme.space_2
    rightPadding: Theme.space_2

    contentItem: Divider { }
}
