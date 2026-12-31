# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme

cmake_minimum_required(VERSION 3.31)

project(binguschat_ui
    VERSION 0.1.0
    DESCRIPTION "Binguschat Qt Quick desktop application"
    LANGUAGES CXX)

# Video tiles draw with QRhi, whose headers come with the private Gui module: the application is
# then tied to the Qt version it was built with, which a shipped build bundles anyway.
set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Gui GuiPrivate Multimedia Qml Quick ShaderTools Svg)

if(UNIX AND NOT APPLE)
    find_package(Qt6 6.8 COMPONENTS DBus)
endif()
qt_standard_project_setup(REQUIRES 6.8)

# Builds for a public deployment set this to that deployment's ID server.
set(BINGUSCHAT_DEFAULT_ID_SERVER "https://id.binguschat.net:8443"
    CACHE STRING "ID server the login screen uses by default")

# GIF search is off without a key. It ends up in the program, so it is no secret, but it stays out of
# the repository.
set(BINGUSCHAT_KLIPY_KEY_FILE "${CMAKE_CURRENT_SOURCE_DIR}/../../klipy-key"
    CACHE FILEPATH "File with the Klipy API key for GIF search; optional")

set(BINGUSCHAT_KLIPY_KEY "")

if(BINGUSCHAT_KLIPY_KEY_FILE AND EXISTS "${BINGUSCHAT_KLIPY_KEY_FILE}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${BINGUSCHAT_KLIPY_KEY_FILE}")
    file(READ "${BINGUSCHAT_KLIPY_KEY_FILE}" BINGUSCHAT_KLIPY_KEY)
    string(STRIP "${BINGUSCHAT_KLIPY_KEY}" BINGUSCHAT_KLIPY_KEY)

    if(NOT BINGUSCHAT_KLIPY_KEY MATCHES "^[A-Za-z0-9_-]*$")
        message(WARNING "${BINGUSCHAT_KLIPY_KEY_FILE} does not hold a Klipy API key")
        set(BINGUSCHAT_KLIPY_KEY "")
    endif()
endif()

if(BINGUSCHAT_KLIPY_KEY STREQUAL "")
    message(STATUS "GIF search: off, no Klipy API key")
else()
    message(STATUS "GIF search: on")
endif()

configure_file(src/build_config.hpp.in generated/build_config.hpp @ONLY)

# Adwaita Sans and Adwaita Mono (SIL Open Font License 1.1), compiled into the application.
include(FetchContent)

FetchContent_Declare(adwaita_fonts
    URL https://download.gnome.org/sources/adwaita-fonts/51/adwaita-fonts-51.0.tar.xz
    URL_HASH SHA256=fa104ae2c1b96580d322f563ffe8b2dfca5296b0eca4971efd2d8011405123d2
    SOURCE_SUBDIR none
    EXCLUDE_FROM_ALL)

# Twemoji, the emoji drawings (graphics CC-BY 4.0; emoji/NOTICE), from the maintained jdecked fork. Its
# Emoji version is the one src/emoji_data.cpp is generated for (tools/generate_emoji.py).
FetchContent_Declare(twemoji
    URL https://github.com/jdecked/twemoji/archive/refs/tags/v17.0.3.tar.gz
    URL_HASH SHA256=a0855654b633045ae2337537e77f1bb4361162f7fcd910e613eaab1d6d9c5fca
    SOURCE_SUBDIR none
    EXCLUDE_FROM_ALL)

FetchContent_MakeAvailable(adwaita_fonts twemoji)

# Qt's generated QML code does not meet the project's warnings. It is added to a QML module's target
# when its directory is finished, so call this deferred.
function(binguschat_quiet_generated_qml target)
    get_target_property(sources ${target} SOURCES)
    list(FILTER sources INCLUDE REGEX "(/\\.rcc/qmlcache/|_qmltyperegistrations\\.cpp$)")
    set_source_files_properties(${sources} TARGET_DIRECTORY ${target}
        PROPERTIES COMPILE_OPTIONS "$<IF:$<BOOL:${BINGUSCHAT_MSVC_FRONTEND}>,/w,-w>")
endfunction()

add_subdirectory(design)

# Everything except main(), so the tests use the same code as the application.
add_library(binguschat_ui STATIC
    src/animated_emoji.cpp
    src/animated_emoji.hpp
    src/attachment_previews.cpp
    src/attachment_previews.hpp
    src/attachment_save.cpp
    src/attachment_save.hpp
    src/avatar.cpp
    src/avatar.hpp
    src/bridge.cpp
    src/bridge.hpp
    src/call_scene.cpp
    src/call_scene.hpp
    src/camera_capture.cpp
    src/camera_capture.hpp
    src/channel_tab.cpp
    src/channel_tab.hpp
    src/client_page.cpp
    src/client_page.hpp
    src/client_page_menus.cpp
    src/client_page_tabs.cpp
    src/compose_box.cpp
    src/compose_box.hpp
    src/composer.cpp
    src/composer.hpp
    src/context_menu.cpp
    src/context_menu.hpp
    src/custom_emoji_object.cpp
    src/custom_emoji_object.hpp
    src/debug_model.cpp
    src/debug_model.hpp
    src/debug_window.cpp
    src/debug_window.hpp
    src/emoji.cpp
    src/emoji.hpp
    src/emoji_animator.cpp
    src/emoji_animator.hpp
    src/emoji_data.cpp
    src/emoji_data.hpp
    src/emoji_image.cpp
    src/emoji_image.hpp
    src/emoji_markup.cpp
    src/emoji_markup.hpp
    src/emoji_panel.cpp
    src/emoji_panel.hpp
    src/emoji_preferences.cpp
    src/emoji_preferences.hpp
    src/emoji_shortcode.cpp
    src/emoji_shortcode.hpp
    src/error_text.cpp
    src/error_text.hpp
    src/formatted_text.cpp
    src/formatted_text.hpp
    src/gif_chooser.cpp
    src/gif_chooser.hpp
    src/gif_image.cpp
    src/gif_image.hpp
    src/gif_library.cpp
    src/gif_library.hpp
    src/guild_channels_page.cpp
    src/guild_emojis_page.cpp
    src/guild_lists_pages.cpp
    src/guild_members_page.cpp
    src/guild_overview_page.cpp
    src/guild_rail.cpp
    src/guild_rail.hpp
    src/guild_roles_page.cpp
    src/guild_settings.cpp
    src/guild_settings.hpp
    src/guild_settings_common.cpp
    src/guild_settings_common.hpp
    src/guild_settings_pages.hpp
    src/found_panel.cpp
    src/found_panel.hpp
    src/guild_store.cpp
    src/guild_store.hpp
    src/icons.cpp
    src/icons.hpp
    src/image_preview.cpp
    src/image_preview.hpp
    src/image_viewer.cpp
    src/image_viewer.hpp
    src/join_dialog.cpp
    src/join_dialog.hpp
    src/linked_images.cpp
    src/linked_images.hpp
    src/login_page.cpp
    src/login_page.hpp
    src/main_window.cpp
    src/main_window.hpp
    src/markdown.cpp
    src/markdown.hpp
    src/message_list.cpp
    src/message_list.hpp
    src/message_model.cpp
    src/message_model.hpp
    src/message_text.cpp
    src/message_text.hpp
    src/message_view.cpp
    src/message_view.hpp
    src/notifications.cpp
    src/notifications.hpp
    src/pins_panel.cpp
    src/pins_panel.hpp
    src/presence_store.cpp
    src/presence_store.hpp
    src/profile_view.cpp
    src/profile_view.hpp
    src/quick.cpp
    src/quick.hpp
    src/saved_gifs.cpp
    src/saved_gifs.hpp
    src/screen_capture.cpp
    src/screen_capture.hpp
    src/screen_share_dialog.cpp
    src/screen_share_dialog.hpp
    src/screen_view.cpp
    src/screen_view.hpp
    src/search_panel.cpp
    src/search_panel.hpp
    src/search_query.cpp
    src/search_query.hpp
    src/settings_account_page.cpp
    src/settings_avatar.cpp
    src/settings_common.cpp
    src/settings_common.hpp
    src/settings_devices_page.cpp
    src/settings_dialog.cpp
    src/settings_dialog.hpp
    src/settings_forms.cpp
    src/settings_profile_page.cpp
    src/settings_system_page.cpp
    src/settings_voice_page.cpp
    src/side_panels.cpp
    src/side_panels.hpp
    src/sidebar_lists.cpp
    src/sidebar_lists.hpp
    src/strings.cpp
    src/strings.hpp
    src/style.cpp
    src/style.hpp
    src/tab_strip.cpp
    src/tab_strip.hpp
    src/twemoji_overlay.cpp
    src/twemoji_overlay.hpp
    src/video_capture.cpp
    src/video_capture.hpp
    src/video_feeds.cpp
    src/video_feeds.hpp
    src/video_file.cpp
    src/video_file.hpp
    src/video_item.cpp
    src/video_item.hpp
    src/video_player.cpp
    src/video_player.hpp
    src/video_renderer.cpp
    src/video_renderer.hpp
    src/video_thumbnails.cpp
    src/video_thumbnails.hpp
    src/voice_store.cpp
    src/voice_store.hpp)

qt_add_resources(binguschat_ui "fonts"
    BIG_RESOURCES
    PREFIX "/fonts"
    BASE "${adwaita_fonts_SOURCE_DIR}"
    FILES
        "${adwaita_fonts_SOURCE_DIR}/sans/AdwaitaSans-Regular.ttf"
        "${adwaita_fonts_SOURCE_DIR}/sans/AdwaitaSans-Italic.ttf"
        "${adwaita_fonts_SOURCE_DIR}/mono/AdwaitaMono-Regular.ttf"
        "${adwaita_fonts_SOURCE_DIR}/mono/AdwaitaMono-Italic.ttf"
        "${adwaita_fonts_SOURCE_DIR}/mono/AdwaitaMono-Bold.ttf"
        "${adwaita_fonts_SOURCE_DIR}/mono/AdwaitaMono-BoldItalic.ttf")

# SVG text: worth compressing as hard as possible, even where rcc would judge it not to pay.
file(GLOB twemoji_drawings CONFIGURE_DEPENDS "${twemoji_SOURCE_DIR}/assets/svg/*.svg")

# Written here rather than with qt_add_resources(FILES), which spends seconds of every configure
# on its per-file work. The names are hex and dashes, so they need no XML escaping.
list(TRANSFORM twemoji_drawings REPLACE "^.*/([^/]+)$" "<file alias=\"\\1\">\\0</file>" OUTPUT_VARIABLE twemoji_entries)
list(JOIN twemoji_entries "\n" twemoji_entries)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/twemoji.qrc"
    CONTENT "<RCC><qresource prefix=\"/twemoji\">\n${twemoji_entries}\n</qresource></RCC>\n")

qt_add_resources(twemoji_sources "${CMAKE_CURRENT_BINARY_DIR}/twemoji.qrc" OPTIONS --compress 19 --threshold 0)

# Linked as objects into each user of the static library, so the linker cannot drop the resource.
add_library(binguschat_twemoji OBJECT ${twemoji_sources})
target_link_libraries(binguschat_twemoji PRIVATE Qt6::Core)
target_link_libraries(binguschat_ui INTERFACE "$<TARGET_OBJECTS:binguschat_twemoji>")
add_dependencies(binguschat_ui binguschat_twemoji)

qt_add_qml_module(binguschat_ui
    URI Binguschat
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Binguschat
    QML_FILES
        qml/AccountDialog.qml
        qml/AccountPage.qml
        qml/AccountBar.qml
        qml/AppearancePage.qml
        qml/AvatarCropper.qml
        qml/CallDock.qml
        qml/CallStage.qml
        qml/CallTile.qml
        qml/ChannelList.qml
        qml/ChannelNotice.qml
        qml/ChannelPane.qml
        qml/ClientView.qml
        qml/CompletionList.qml
        qml/ComposeArea.qml
        qml/ConfirmDialog.qml
        qml/DebugConsole.qml
        qml/DevicesPage.qml
        qml/EditFooter.qml
        qml/EmojiPanel.qml
        qml/FoundView.qml
        qml/GifPanel.qml
        qml/GuildAuditPage.qml
        qml/GuildBansPage.qml
        qml/GuildChannelsPage.qml
        qml/GuildEmojisPage.qml
        qml/GuildIcon.qml
        qml/GuildInvitesPage.qml
        qml/GuildMembersPage.qml
        qml/GuildOverviewPage.qml
        qml/GuildPage.qml
        qml/GuildRail.qml
        qml/GuildRolesPage.qml
        qml/GuildSettingsWindow.qml
        qml/GuildTablePage.qml
        qml/GuildTitleBar.qml
        qml/Hint.qml
        qml/ImageViewer.qml
        qml/JoinWindow.qml
        qml/LoginPage.qml
        qml/MainView.qml
        qml/MemberList.qml
        qml/MessageItem.qml
        qml/MessageStage.qml
        qml/NotificationsPage.qml
        qml/PickList.qml
        qml/Profile.qml
        qml/ProfilePage.qml
        qml/ReactionChip.qml
        qml/RecoveryCode.qml
        qml/ScreenControls.qml
        qml/ScreenShareWindow.qml
        qml/ScreenWindow.qml
        qml/VideoControls.qml
        qml/VideoScreen.qml
        qml/VideoSurface.qml
        qml/SettingsPage.qml
        qml/SettingsWindow.qml
        qml/SideListBody.qml
        qml/SwatchRow.qml
        qml/SystemPage.qml
        qml/TabHeader.qml
        qml/VoicePage.qml)

cmake_language(DEFER CALL binguschat_quiet_generated_qml binguschat_ui)

qt_add_shaders(binguschat_ui "shaders"
    PREFIX "/shaders"
    BASE shaders
    FILES
        shaders/video.vert
        shaders/video.frag)

# The application's texts (tools/check_strings.py checks them against the code).
qt_add_resources(binguschat_ui "strings"
    PREFIX "/strings"
    BASE strings
    FILES
        strings/en.json)

# Feather icons (MIT, icons/feather/LICENSE).
qt_add_resources(binguschat_ui "icons"
    PREFIX "/icons"
    BASE icons/feather
    FILES
        icons/feather/alert-circle.svg
        icons/feather/arrow-down.svg
        icons/feather/arrow-up.svg
        icons/feather/award.svg
        icons/feather/check.svg
        icons/feather/chevron-down.svg
        icons/feather/chevron-left.svg
        icons/feather/chevron-right.svg
        icons/feather/clock.svg
        icons/feather/coffee.svg
        icons/feather/corner-up-left.svg
        icons/feather/download.svg
        icons/feather/external-link.svg
        icons/feather/eye-off.svg
        icons/feather/eye.svg
        icons/feather/feather.svg
        icons/feather/file.svg
        icons/feather/flag.svg
        icons/feather/hash.svg
        icons/feather/headphones.svg
        icons/feather/heart.svg
        icons/feather/info.svg
        icons/feather/map.svg
        icons/feather/maximize.svg
        icons/feather/mic-off.svg
        icons/feather/mic.svg
        icons/feather/minimize.svg
        icons/feather/monitor.svg
        icons/feather/package.svg
        icons/feather/phone-off.svg
        icons/feather/pause.svg
        icons/feather/play.svg
        icons/feather/plus.svg
        icons/feather/search.svg
        icons/feather/settings.svg
        icons/feather/sidebar.svg
        icons/feather/smile.svg
        icons/feather/star-filled.svg
        icons/feather/star.svg
        icons/feather/trash-2.svg
        icons/feather/user.svg
        icons/feather/video-off.svg
        icons/feather/video.svg
        icons/feather/volume-1.svg
        icons/feather/volume-2.svg
        icons/feather/volume-x.svg
        icons/feather/volume.svg
        icons/feather/x.svg
        icons/feather/zoom-in.svg
        icons/feather/zoom-out.svg)

# Lucide icons (ISC, icons/lucide/LICENSE), drawn like Feather's, for what Feather has no icon for.
qt_add_resources(binguschat_ui "lucide-icons"
    PREFIX "/icons"
    BASE icons/lucide
    FILES
        icons/lucide/pin.svg
        icons/lucide/pin-off.svg)

target_include_directories(binguschat_ui PUBLIC src ${CMAKE_CURRENT_BINARY_DIR}/generated)

target_link_libraries(binguschat_ui
    PUBLIC binguschat::core binguschat_design Qt6::Multimedia Qt6::Quick Qt6::Svg
    PRIVATE binguschat::options Qt6::GuiPrivate)

if(TARGET Qt6::DBus)
    target_link_libraries(binguschat_ui PRIVATE Qt6::DBus)
    target_compile_definitions(binguschat_ui PRIVATE BINGUSCHAT_DBUS_NOTIFICATIONS)
endif()

if(WIN32)
    target_sources(binguschat_ui PRIVATE src/notifications_windows.cpp)
    target_link_libraries(binguschat_ui PRIVATE WindowsApp shell32)
endif()

qt_add_executable(binguschat WIN32 src/main.cpp)
target_link_libraries(binguschat PRIVATE binguschat_ui binguschat_uiplugin binguschat_designplugin binguschat::options)
target_compile_definitions(binguschat PRIVATE BINGUSCHAT_VERSION="${PROJECT_VERSION}")

# The version information Explorer shows in the file's properties, and the program folder that
# `cmake --install` lays out.
if(WIN32)
    configure_file(src/binguschat.rc.in generated/binguschat.rc @ONLY)
    target_sources(binguschat PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/binguschat.rc")

    include(WindowsBundle)
    binguschat_windows_bundle(binguschat)
endif()

if(BINGUSCHAT_BUILD_TESTS)
    add_subdirectory(tests)
endif()
