# Copyright (c) 2026 leleneme
#
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.

cmake_minimum_required(VERSION 3.31)

project(binguschat_ui
    VERSION 0.1.0
    DESCRIPTION "Binguschat Qt Widgets desktop application"
    LANGUAGES CXX)

# Qt comes from the system (or the Qt installer), not FetchContent. 6.8 is the oldest supported LTS.
# Svg is qlementine's; found here too, so the executables that link it see the target.
find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets Svg)

# Desktop notifications go over D-Bus (org.freedesktop.Notifications) where there is one.
if(UNIX AND NOT APPLE)
    find_package(Qt6 6.8 COMPONENTS DBus)
endif()
qt_standard_project_setup(REQUIRES 6.8)

# Phantom draws every widget the same way on every platform, like Fusion but with many fixes.
# Upstream is Qt 5 only, so it is vendored with a Qt 6 port (third_party/phantomstyle/README.md).
# Our own palettes go with it, so the desktop's Qt style and color theme don't change the look.
add_subdirectory(third_party/phantomstyle)

# qlementine (MIT), a modern QStyle with its own light and dark themes: the other style the app can
# use. Which one is a define in src/style.hpp (BINGUSCHAT_STYLE); both are always built, so
# switching needs no reconfigure. Pinned by archive hash, like the core's dependencies.
include(FetchContent)

FetchContent_Declare(qlementine
    URL https://github.com/oclero/qlementine/archive/refs/tags/v1.5.2.tar.gz
    URL_HASH SHA256=e59107e4ea2d70393dddec0c246d59fe30bd4b20360255ae56cf793ac45187d8
    SYSTEM
    EXCLUDE_FROM_ALL)

set(QLEMENTINE_SANDBOX OFF CACHE BOOL "" FORCE)
set(QLEMENTINE_SHOWCASE OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(qlementine)

# The ID server the login screen offers until the user picks another under Advanced. Builds for a
# public deployment set it to that deployment's ID server; the default is the local development one
# (dev/README.md).
set(BINGUSCHAT_DEFAULT_ID_SERVER "https://id.binguschat.localhost:8443"
    CACHE STRING "ID server the login screen uses by default")

configure_file(src/build_config.hpp.in generated/build_config.hpp @ONLY)

# Everything except main(), so the tests use the same code as the application.
add_library(binguschat_ui STATIC
    src/avatar.cpp
    src/avatar.hpp
    src/avatar_cropper.cpp
    src/avatar_cropper.hpp
    src/bridge.cpp
    src/bridge.hpp
    src/client_page.cpp
    src/client_page.hpp
    src/composer.cpp
    src/composer.hpp
    src/debug_model.cpp
    src/debug_model.hpp
    src/debug_window.cpp
    src/debug_window.hpp
    src/guild_rail.cpp
    src/guild_rail.hpp
    src/guild_store.cpp
    src/guild_store.hpp
    src/join_dialog.cpp
    src/join_dialog.hpp
    src/login_page.cpp
    src/login_page.hpp
    src/main_window.cpp
    src/main_window.hpp
    src/message_model.cpp
    src/message_model.hpp
    src/message_view.cpp
    src/message_view.hpp
    src/notifications.cpp
    src/notifications.hpp
    src/settings_dialog.cpp
    src/settings_dialog.hpp
    src/style.cpp
    src/style.hpp)

target_include_directories(binguschat_ui PUBLIC src ${CMAKE_CURRENT_BINARY_DIR}/generated)

target_link_libraries(binguschat_ui
    PUBLIC binguschat::core Qt6::Widgets
    PRIVATE phantomstyle::phantomstyle qlementine::qlementine binguschat::options)

if(TARGET Qt6::DBus)
    target_link_libraries(binguschat_ui PRIVATE Qt6::DBus)
    target_compile_definitions(binguschat_ui PRIVATE BINGUSCHAT_DBUS_NOTIFICATIONS)
endif()

qt_add_executable(binguschat src/main.cpp)
target_link_libraries(binguschat PRIVATE binguschat_ui binguschat::options)

# Development aid: a gallery of widgets with a light/dark switcher, for checking the style.
option(BINGUSCHAT_BUILD_STYLE_PREVIEW "Build the widget style preview tool" ON)

if(BINGUSCHAT_BUILD_STYLE_PREVIEW)
    qt_add_executable(binguschat_style_preview tools/style_preview.cpp)
    target_link_libraries(binguschat_style_preview PRIVATE binguschat_ui binguschat::options)
endif()

if(BINGUSCHAT_BUILD_TESTS)
    add_subdirectory(tests)
endif()
