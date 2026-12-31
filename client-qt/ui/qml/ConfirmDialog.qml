// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import Binguschat.Design

// Cancel has the focus, so Enter doesn't confirm.
Dialog {
    id: dialog

    property string message
    property string confirm_text
    property bool destructive: true

    // Comes before `closed`.
    signal confirmed

    width: Theme.dialog_width

    onOpened: cancel.forceActiveFocus(Qt.TabFocusReason)

    contentItem: Label {
        text: dialog.message
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    footer: DialogButtons {
        Button {
            id: cancel

            text: qsTrId("dialog.cancel")
            onActivated: dialog.close()
        }

        Button {
            text: dialog.confirm_text
            variant: dialog.destructive ? "danger" : "primary"
            onActivated: {
                dialog.confirmed()
                dialog.close()
            }
        }
    }
}
