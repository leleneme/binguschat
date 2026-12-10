# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme

# The design system: the tokens and the components every QML view is built from, as the
# Binguschat.Design module. It depends on nothing else in the client: the application gives it the
# theme's colors (ThemeColors::set) and serves image://icon and image://avatar.
add_library(binguschat_design STATIC
    theme_colors.cpp
    theme_colors.hpp)

target_include_directories(binguschat_design PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(binguschat_design
    PUBLIC Qt6::Quick
    PRIVATE binguschat::options)

set_source_files_properties(Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(binguschat_design
    URI Binguschat.Design
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/Binguschat/Design
    QML_FILES
        Avatar.qml
        Badge.qml
        Banner.qml
        Button.qml
        Card.qml
        CheckBox.qml
        ComboBox.qml
        Dialog.qml
        DialogButtons.qml
        Divider.qml
        Elevation.qml
        FieldBackground.qml
        FloatingSurface.qml
        FocusRing.qml
        Icon.qml
        IconButton.qml
        Label.qml
        LevelSlider.qml
        ListRow.qml
        Menu.qml
        MenuBar.qml
        MenuBarItem.qml
        MenuItem.qml
        MenuSeparator.qml
        RadioButton.qml
        ScrollBar.qml
        SectionLabel.qml
        SegmentedControl.qml
        SplitView.qml
        Slider.qml
        Spinner.qml
        Switch.qml
        TabBar.qml
        TabButton.qml
        Table.qml
        TextArea.qml
        TextField.qml
        Theme.qml
        Tint.qml
        ToolTip.qml)

cmake_language(DEFER CALL binguschat_quiet_generated_qml binguschat_design)
