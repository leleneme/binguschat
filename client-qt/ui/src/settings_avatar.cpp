// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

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
        return std::unexpected { qtTrId("profile_settings.animated_pictures_not_supported") };
    }

    QImage image = reader.read();

    if (image.isNull()) {
        qWarning("Cannot read the picture: %s", qUtf8Printable(reader.errorString()));
        return std::unexpected { qtTrId("profile_settings.could_not_read_picture") };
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
        return std::unexpected { qtTrId("profile_settings.picture_too_large_even") };
    }

    return prepared;
}

std::expected<PreparedAvatar, QString> prepare_avatar(const QString& path)
{
    return read_avatar(path).and_then(encode_avatar);
}

} // namespace binguschat::ui
