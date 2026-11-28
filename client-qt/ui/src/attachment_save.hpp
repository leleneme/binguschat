// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QString>

class QWidget;

namespace binguschat::ui {

struct SaveResult {
    enum class Status {
        SAVED,
        CANCELED,
        FAILED,
    };

    Status status = Status::CANCELED;
    QString folder;

    // The name it was saved under.
    QString name;
    QString error;

    // What to tell the user; empty when they canceled.
    [[nodiscard]] QString notice() const;
};

// Asks for a folder, starting in the last one used and else the Downloads folder, and copies `file`
// there under the attachment's `filename`.
[[nodiscard]] SaveResult save_attachment(QWidget* parent, const QString& file, const QString& filename);

} // namespace binguschat::ui
