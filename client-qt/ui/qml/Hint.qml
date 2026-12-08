// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Layouts
import Binguschat.Design

// Text that explains what is around it, quiet and wrapped to the width it is given.
Label {
    Layout.fillWidth: true
    quiet: true
    wrapMode: Text.Wrap
    elide: Text.ElideNone
}
