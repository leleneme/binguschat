# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme

find_package(Qt6 6.8 REQUIRED COMPONENTS Test)

# One QtTest executable per test class, as QtTest expects. The QML modules' plugins are linked in, as
# in the application, for the windows written in QML.
foreach(suite bridge_tests emoji_tests main_window_tests markdown_tests)
    qt_add_executable(${suite} ${suite}.cpp)
    target_link_libraries(${suite} PRIVATE binguschat_ui binguschat_uiplugin binguschat_designplugin binguschat::options Qt6::Test)
    add_test(NAME ${suite} COMMAND ${suite})

    # Widgets render without a display, so tests run headless and in CI.
    set_tests_properties(${suite} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# ThreadSanitizer cannot check code that runs through an uninstrumented Qt: Qt's mutexes use futexes
# directly, so TSan does not see them and reports races in Qt's own event queue, test logger and D-Bus
# threads. The Qt-free core keeps full ThreadSanitizer coverage; these suites run under ASan and UBSan.
if(BINGUSCHAT_TSAN)
    set_tests_properties(bridge_tests emoji_tests main_window_tests markdown_tests PROPERTIES DISABLED TRUE)
endif()
