// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick

Rectangle {
    property bool vertical: false

    implicitWidth: vertical ? Theme.border_width : 100
    implicitHeight: vertical ? 100 : Theme.border_width
    color: Theme.border
}
