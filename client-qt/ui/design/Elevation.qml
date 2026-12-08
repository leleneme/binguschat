// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Effects

// The shadow under what floats above a view: menus, lists that drop down, dialogs. Fill the
// floating surface with it, under the surface, and give it the surface's radius.
RectangularShadow {
    color: Theme.shadow
    blur: 24
    offset.y: 6
}
