// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "bridge.hpp"
#include "build_config.hpp"
#include "main_window.hpp"
#include "style.hpp"

#include <binguschat/core/log.hpp>
#include <binguschat/core/paths.hpp>

#include <QGuiApplication>
#include <QCommandLineParser>
#include <QPixmapCache>
#include <QSurfaceFormat>
#include <QSysInfo>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(BinguschatPlugin)
Q_IMPORT_QML_PLUGIN(Binguschat_DesignPlugin)

namespace {

void log_qt_message(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    std::string text = qFormatLogMessage(type, context, message).toStdString();

    switch (type) {
    case QtDebugMsg:
    case QtInfoMsg:
        binguschat::core::log_info(text);
        break;
    case QtWarningMsg:
        binguschat::core::log_warning(text);
        break;
    case QtCriticalMsg:
    case QtFatalMsg:
        binguschat::core::log_error(text);
        break;
    }
}

void start_logging()
{
    qInstallMessageHandler(log_qt_message);

    std::filesystem::path directory = binguschat::core::executable_directory();

    if (directory.empty() || !binguschat::core::open_log_file(directory / "binguschat.log")) {
        binguschat::core::log_warning("cannot write binguschat.log next to the program");
    }
}

} // namespace

int main(int argc, char* argv[])
{
    // Before the application: Qt reports a missing platform plugin while creating it.
    start_logging();

    QGuiApplication application { argc, argv };
    QGuiApplication::setApplicationName("Binguschat");
    QGuiApplication::setOrganizationName("Binguschat");
    QGuiApplication::setApplicationVersion(BINGUSCHAT_VERSION);

    binguschat::core::log_info(QStringLiteral("Binguschat %1 on %2 (%3, %4), Qt %5, %6")
            .arg(QStringLiteral(BINGUSCHAT_VERSION), QSysInfo::prettyProductName(), QSysInfo::kernelVersion(),
                QSysInfo::currentCpuArchitecture(), QString::fromLatin1(qVersion()), QGuiApplication::platformName())
            .toStdString());

    // On Wayland, a swap that waits for the display makes every resize step wait on the compositor.
    // Frame callbacks still pace animations, and the compositor never tears.
    if (QGuiApplication::platformName().startsWith(u"wayland")) {
        if (!qEnvironmentVariableIsSet("QSG_RENDER_LOOP")) {
            qputenv("QSG_RENDER_LOOP", "basic");
        }

        QSurfaceFormat format = QSurfaceFormat::defaultFormat();
        format.setSwapInterval(0);
        QSurfaceFormat::setDefaultFormat(format);
    }

    // Qt's 10 MB would hold barely one screen of picture previews, which then decode again on every paint.
    QPixmapCache::setCacheLimit(64 * 1024);

    QCommandLineParser parser;
    parser.setApplicationDescription(QGuiApplication::translate("main", "Binguschat desktop client"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption data_dir { "data-dir",
        QGuiApplication::translate("main", "Keep the account, guilds, settings and cache in <directory> instead of the user's "
                                        "directories, so another account can run at the same time."),
        QGuiApplication::translate("main", "directory") };
    parser.addOption(data_dir);
    parser.process(application);

    if (parser.isSet(data_dir) && parser.value(data_dir).isEmpty()) {
        parser.showMessageAndExit(QCommandLineParser::MessageType::Error,
            QGuiApplication::translate("main", "--data-dir needs a directory."), 2);
    }

    binguschat::ui::install_style(application);

    // The bridge outlives the window that refers to it.
    // Without user directories the core still runs, keeping everything in memory.
    binguschat::core::Config config;

    // The debug window (F12) shows what the core records while it is open.
    config.debug_capture = true;
    config.preload_audio = true;
    config.klipy.key = binguschat::ui::KLIPY_KEY;

    if (parser.isSet(data_dir)) {
        auto directories = binguschat::core::directories_in(parser.value(data_dir).toStdU16String());
        config.database_path = binguschat::core::database_path(directories);
        config.cache_directory = directories.cache;
    } else if (auto directories = binguschat::core::user_directories()) {
        config.database_path = binguschat::core::database_path(*directories);
        config.cache_directory = directories->cache;
    }

    binguschat::ui::Bridge bridge { config };
    binguschat::ui::MainWindow window { bridge };
    window.show();

    return QGuiApplication::exec();
}
