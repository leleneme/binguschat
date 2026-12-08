// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "quick.hpp"

#include "avatar.hpp"
#include "icons.hpp"
#include "style.hpp"

#include <QCoreApplication>
#include <QEvent>
#include <QPainter>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QUrl>
#include <QUrlQuery>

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

} // namespace

QQmlEngine& quick_engine()
{
    static QQmlEngine* engine = [] {
        auto* created = new QQmlEngine { QCoreApplication::instance() };
        created->addImageProvider(QStringLiteral("icon"), new IconProvider);
        created->addImageProvider(QStringLiteral("avatar"), new AvatarProvider);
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

ThemeColors::ThemeColors(QObject* parent)
    : QObject { parent }
{
    QCoreApplication::instance()->installEventFilter(this);
}

bool ThemeColors::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == QCoreApplication::instance() && event->type() == QEvent::ApplicationPaletteChange) {
        emit changed();
    }

    return QObject::eventFilter(watched, event);
}

bool ThemeColors::dark()
{
    return dark_theme();
}

QColor ThemeColors::content()
{
    return theme_tokens().content;
}

QColor ThemeColors::raised()
{
    return theme_tokens().raised;
}

QColor ThemeColors::sidebar()
{
    return theme_tokens().sidebar;
}

QColor ThemeColors::line()
{
    return theme_tokens().line;
}

QColor ThemeColors::line_soft()
{
    return theme_tokens().line_soft;
}

QColor ThemeColors::text()
{
    return theme_tokens().text;
}

QColor ThemeColors::text_2()
{
    return theme_tokens().text_2;
}

QColor ThemeColors::accent()
{
    return theme_tokens().accent;
}

QColor ThemeColors::hover()
{
    return theme_tokens().hover;
}

QColor ThemeColors::error()
{
    return theme_tokens().error;
}

QColor ThemeColors::online()
{
    return theme_tokens().online;
}

QColor ThemeColors::badge()
{
    return theme_tokens().badge;
}

} // namespace binguschat::ui
