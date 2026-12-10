// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QString>

#include <functional>

class QObject;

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
// Downloads folder, and copies it there; `done` runs unless the user cancels or `receiver` is gone.
void save_attachment(QObject* receiver, const QString& file, const QString& filename, std::function<void(const SaveResult&)> done);

} // namespace binguschat::ui
