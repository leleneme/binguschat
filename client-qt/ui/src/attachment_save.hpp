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

// Asks where to save `file`, suggesting the attachment's `filename` in the last folder used, else the
// Downloads folder, and copies it there.
[[nodiscard]] SaveResult save_attachment(QWidget* parent, const QString& file, const QString& filename);

} // namespace binguschat::ui
