# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme

find_package(Qt6 6.8 REQUIRED COMPONENTS Test)

# One executable per test class, as QtTest expects.
foreach(suite bridge_tests emoji_tests main_window_tests markdown_tests)
    qt_add_executable(${suite} ${suite}.cpp)
    target_link_libraries(${suite} PRIVATE binguschat_ui binguschat_uiplugin binguschat_designplugin binguschat::options Qt6::Test)
    add_test(NAME ${suite} COMMAND ${suite})

    set_tests_properties(${suite} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# TSan cannot see an uninstrumented Qt's futex-based mutexes and reports false races in Qt's own
# threads. The Qt-free core keeps full TSan coverage.
if(BINGUSCHAT_TSAN)
    set_tests_properties(bridge_tests emoji_tests main_window_tests markdown_tests PROPERTIES DISABLED TRUE)
endif()
