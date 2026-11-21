// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "bridge.hpp"
#include "main_window.hpp"
#include "style.hpp"

#include <binguschat/core/paths.hpp>

#include <QApplication>

int main(int argc, char* argv[])
{
    QApplication application { argc, argv };
    QApplication::setApplicationName("Binguschat");
    QApplication::setOrganizationName("Binguschat");

    binguschat::ui::install_style(application);

    // The bridge outlives the window that refers to it.
    // Without user directories the core still runs, keeping everything in memory.
    binguschat::core::Config config;

    // The debug window (F12) shows what the core records while it is open.
    config.debug_capture = true;

    if (auto directories = binguschat::core::user_directories()) {
        config.database_path = binguschat::core::database_path(*directories);
        config.cache_directory = directories->cache;
    }

    binguschat::ui::Bridge bridge { config };
    binguschat::ui::MainWindow window { bridge };
    window.show();

    return QApplication::exec();
}
