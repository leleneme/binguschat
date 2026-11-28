// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "attachment_save.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QStandardPaths>

namespace binguschat::ui {

namespace {

    QString last_folder;

    QString safe_name(const QString& filename)
    {
        QString name;

        for (QChar c : filename) {
            name += c == u'/' || c == u'\\' || c.category() == QChar::Other_Control ? u'_' : c;
        }

        name = name.trimmed();

        if (name.isEmpty() || name.count(u'.') == name.size()) {
            return QStringLiteral("attachment");
        }

        return name;
    }

    QString free_name(const QDir& folder, const QString& name)
    {
        if (!folder.exists(name)) {
            return name;
        }

        QFileInfo info { name };
        QString base = info.completeBaseName();
        QString suffix = info.suffix().isEmpty() ? QString { } : u'.' + info.suffix();

        for (int n = 1;; ++n) {
            QString candidate = QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(suffix);

            if (!folder.exists(candidate)) {
                return candidate;
            }
        }
    }

} // namespace

QString SaveResult::notice() const
{
    switch (status) {
    case Status::SAVED:
        return QCoreApplication::translate("SaveResult", "Saved %1 to %2").arg(name, QDir::toNativeSeparators(folder));
    case Status::FAILED:
        return QCoreApplication::translate("SaveResult", "Could not save %1: %2").arg(name, error);
    case Status::CANCELED:
        break;
    }

    return { };
}

SaveResult save_attachment(QWidget* parent, const QString& file, const QString& filename)
{
    QString start = last_folder;

    if (start.isEmpty() || !QFileInfo { start }.isDir()) {
        start = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    }

    if (start.isEmpty()) {
        start = QDir::homePath();
    }

    QDir directory { start };
    QString suggested = directory.filePath(free_name(directory, safe_name(filename)));
    QString target = QFileDialog::getSaveFileName(parent, QCoreApplication::translate("SaveResult", "Save File"), suggested);

    if (target.isEmpty()) {
        return { };
    }

    QFileInfo chosen { target };
    last_folder = chosen.absolutePath();

    SaveResult result { SaveResult::Status::SAVED, chosen.absolutePath(), chosen.fileName(), { } };

    // The dialog already asked before replacing a file, and a copy never overwrites.
    if (chosen.exists() && !QFile::remove(target)) {
        result.status = SaveResult::Status::FAILED;
        result.error = QCoreApplication::translate("SaveResult", "the existing file could not be replaced");
        return result;
    }

    QFile source { file };

    if (!source.copy(target)) {
        result.status = SaveResult::Status::FAILED;
        result.error = source.errorString();
    }

    return result;
}

} // namespace binguschat::ui
