// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

// Development aid: every token and component of Binguschat.Design in each state, light or dark.

#include "quick.hpp"
#include "style.hpp"

#include <QGuiApplication>
#include <QCommandLineParser>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QTimer>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Binguschat_DesignPlugin)

namespace {

class Gallery : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;

    Q_INVOKABLE void set_dark(bool dark)
    {
        binguschat::ui::set_theme_mode(dark ? binguschat::ui::ThemeMode::DARK : binguschat::ui::ThemeMode::LIGHT);
    }

    Q_INVOKABLE [[nodiscard]] QString avatar(const QString& name, const QString& key) const
    {
        return binguschat::ui::avatar_url({ }, name, key);
    }
};

} // namespace

int main(int argc, char* argv[])
{
    QGuiApplication application { argc, argv };

    QCommandLineParser parser;
    parser.addHelpOption();
    QCommandLineOption light { "light", "Start in the light theme." };
    QCommandLineOption screenshot { "screenshot", "Save the whole gallery to <file>, then quit.", "file" };
    parser.addOptions({ light, screenshot });
    parser.process(application);

    binguschat::ui::install_style(application);
    binguschat::ui::set_theme_mode(parser.isSet(light) ? binguschat::ui::ThemeMode::LIGHT : binguschat::ui::ThemeMode::DARK);

    Gallery gallery;
    QQuickView view { &binguschat::ui::quick_engine(), nullptr };
    view.setTitle(QStringLiteral("Binguschat design gallery"));
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setInitialProperties({
        { QStringLiteral("gallery"), QVariant::fromValue(&gallery) },
        { QStringLiteral("dark"), !parser.isSet(light) },
    });
    view.loadFromModule(QStringLiteral("Binguschat.Gallery"), QStringLiteral("Gallery"));
    view.resize(1100, 800);
    view.show();

    // Once laid out at its normal size, the gallery is made as tall as its content, then saved.
    if (parser.isSet(screenshot)) {
        QString file = parser.value(screenshot);

        QTimer::singleShot(300, &view, [&view] {
            QQuickItem* root = view.rootObject();
            view.resize(1100, root != nullptr ? root->property("full_height").toInt() : 800);
        });

        QTimer::singleShot(800, &view, [&view, file] {
            view.grabWindow().save(file);
            QGuiApplication::quit();
        });
    }

    return QGuiApplication::exec();
}

#include "design_gallery.moc"
