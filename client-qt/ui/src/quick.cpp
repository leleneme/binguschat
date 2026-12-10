// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "quick.hpp"

#include "avatar.hpp"
#include "icons.hpp"

#include <QCoreApplication>
#include <QHash>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QUrl>
#include <QUrlQuery>

#if defined(Q_OS_WIN)
    #include <QDir>

    #include <shlobj.h>
    #include <windows.h>
#endif

#include <algorithm>

namespace binguschat::ui {

namespace {

    constexpr int DEFAULT_SIDE = 64;

    QUrlQuery query_of(const QString& id, QString& path)
    {
        qsizetype mark = id.indexOf(u'?');
        path = mark < 0 ? id : id.left(mark);
        return QUrlQuery { mark < 0 ? QString { } : id.mid(mark + 1) };
    }

    int side_of(const QSize& requested)
    {
        return requested.width() > 0 ? requested.width() : DEFAULT_SIDE;
    }

    class IconProvider : public QQuickImageProvider {
    public:
        IconProvider()
            : QQuickImageProvider { QQuickImageProvider::Pixmap }
        {
        }

        QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requested) override
        {
            QString name;
            QUrlQuery query = query_of(id, name);
            QColor color = QColor::fromString(query.queryItemValue(QStringLiteral("color"), QUrl::FullyDecoded));

            QPixmap pixmap = feather_pixmap(name, side_of(requested), color.isValid() ? color : Qt::black, 1);
            *size = pixmap.size();
            return pixmap;
        }
    };

    class AvatarProvider : public QQuickImageProvider {
    public:
        AvatarProvider()
            : QQuickImageProvider { QQuickImageProvider::Pixmap }
        {
        }

        QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requested) override
        {
            QString key;
            QUrlQuery query = query_of(id, key);
            int side = side_of(requested);

            QPixmap pixmap { side, side };
            pixmap.fill(Qt::transparent);

            QPainter painter { &pixmap };
            QPixmap picture = avatar_pixmap(query.queryItemValue(QStringLiteral("file"), QUrl::FullyDecoded), side, 1);
            paint_avatar(painter, QRectF { 0, 0, static_cast<double>(side), static_cast<double>(side) }, picture,
                query.queryItemValue(QStringLiteral("name"), QUrl::FullyDecoded), QUrl::fromPercentEncoding(key.toUtf8()));

            *size = pixmap.size();
            return pixmap;
        }
    };

    QHash<QString, QImage>& held_images()
    {
        static QHash<QString, QImage> images;
        return images;
    }

    class HeldImageProvider : public QQuickImageProvider {
    public:
        HeldImageProvider()
            : QQuickImageProvider { QQuickImageProvider::Image }
        {
        }

        QImage requestImage(const QString& id, QSize* size, const QSize& requested) override
        {
            QImage image = held_images().value(id);

            if (requested.isValid() && !image.isNull()) {
                image = image.scaled(requested, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            }

            *size = image.size();
            return image;
        }
    };

#if defined(Q_OS_WIN)
    // On Windows an application is named by its program's path, and the icon is the program's own.
    QPixmap program_icon(const QString& path, int side)
    {
        HICON icon = nullptr;
        auto native = QDir::toNativeSeparators(path).toStdWString();

        if (FAILED(SHDefExtractIconW(native.c_str(), 0, 0, &icon, nullptr, static_cast<UINT>(side))) || icon == nullptr) {
            return { };
        }

        QPixmap pixmap = QPixmap::fromImage(QImage::fromHICON(icon));
        DestroyIcon(icon);
        return pixmap;
    }
#endif

    class AppIconProvider : public QQuickImageProvider {
    public:
        AppIconProvider()
            : QQuickImageProvider { QQuickImageProvider::Pixmap }
        {
        }

        QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requested) override
        {
            QString name = QUrl::fromPercentEncoding(id.toUtf8());
            int side = side_of(requested);

#if defined(Q_OS_WIN)
            QPixmap pixmap = name.isEmpty() ? QPixmap { } : program_icon(name, side);
#else
            QIcon icon = name.isEmpty() ? QIcon { } : QIcon::fromTheme(name.toLower());

            if (icon.isNull()) {
                icon = QIcon::fromTheme(QStringLiteral("application-x-executable"));
            }

            QPixmap pixmap = icon.pixmap(side, side);
#endif

            if (pixmap.isNull()) {
                pixmap = QPixmap { side, side };
                pixmap.fill(Qt::transparent);
            }

            *size = pixmap.size();
            return pixmap;
        }
    };

} // namespace

QQmlEngine& quick_engine()
{
    static QQmlEngine* engine = [] {
        auto* created = new QQmlEngine { QCoreApplication::instance() };
        created->addImageProvider(QStringLiteral("icon"), new IconProvider);
        created->addImageProvider(QStringLiteral("avatar"), new AvatarProvider);
        created->addImageProvider(QStringLiteral("app"), new AppIconProvider);
        created->addImageProvider(QStringLiteral("held"), new HeldImageProvider);
        return created;
    }();

    return *engine;
}

QString avatar_url(const QString& file, const QString& name, const QString& key)
{
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("file"), QString::fromUtf8(QUrl::toPercentEncoding(file)));
    query.addQueryItem(QStringLiteral("name"), QString::fromUtf8(QUrl::toPercentEncoding(name)));

    return QStringLiteral("image://avatar/%1?%2").arg(QString::fromUtf8(QUrl::toPercentEncoding(key)), query.toString(QUrl::FullyEncoded));
}

QString hold_image(const QImage& image)
{
    static quint64 next = 0;
    QString id = QString::number(++next);
    held_images().insert(id, image);
    return QStringLiteral("image://held/") + id;
}

void release_image(const QString& url)
{
    held_images().remove(url.section(u'/', -1));
}

QString app_icon_url(const QString& name)
{
    return QStringLiteral("image://app/") + QString::fromUtf8(QUrl::toPercentEncoding(name));
}

} // namespace binguschat::ui
