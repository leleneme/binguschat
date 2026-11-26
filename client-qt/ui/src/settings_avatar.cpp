// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "settings_dialog.hpp"
#include "settings_common.hpp"

#include <QBuffer>
#include <QImageReader>

#include <algorithm>

namespace binguschat::ui {

std::expected<QImage, QString> read_avatar(const QString& path)
{
    QImageReader reader { path };
    reader.setAutoTransform(true);

    if (reader.supportsAnimation() && reader.imageCount() > 1) {
        return std::unexpected { SettingsDialog::tr("Animated pictures are not supported.") };
    }

    QImage image = reader.read();

    if (image.isNull()) {
        return std::unexpected { SettingsDialog::tr("Could not read the picture: %1").arg(reader.errorString()) };
    }

    return image;
}

std::expected<PreparedAvatar, QString> encode_avatar(QImage image)
{
    // The ID server takes square pictures only: keep the middle of anything else.
    int side = std::min(image.width(), image.height());

    if (image.width() != image.height()) {
        image = image.copy((image.width() - side) / 2, (image.height() - side) / 2, side, side);
    }

    if (side > AVATAR_SIDE) {
        image = image.scaled(AVATAR_SIDE, AVATAR_SIDE, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }

    PreparedAvatar prepared { { }, QStringLiteral("image/png") };
    QBuffer buffer { &prepared.image };
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");

    if (prepared.image.size() > MAX_AVATAR_BYTES) {
        prepared.image.clear();
        buffer.seek(0);
        image.convertToFormat(QImage::Format_RGB32).save(&buffer, "JPEG", 90);
        prepared.content_type = QStringLiteral("image/jpeg");
    }

    if (prepared.image.isEmpty() || prepared.image.size() > MAX_AVATAR_BYTES) {
        return std::unexpected { SettingsDialog::tr("The picture is too large, even made smaller.") };
    }

    return prepared;
}

std::expected<PreparedAvatar, QString> prepare_avatar(const QString& path)
{
    return read_avatar(path).and_then(encode_avatar);
}

} // namespace binguschat::ui
