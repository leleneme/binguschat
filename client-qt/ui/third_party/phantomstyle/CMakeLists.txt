# Vendored Phantom style (LGPL-2.1, see LICENSE), ported to Qt 6. See README.md.

add_library(phantomstyle STATIC
    phantomcolor.cpp
    phantomcolor.h
    phantomstyle.cpp
    phantomstyle.h
    phantomtweak.h)

add_library(phantomstyle::phantomstyle ALIAS phantomstyle)

# phantomstyle.cpp includes its own moc output.
set_target_properties(phantomstyle PROPERTIES AUTOMOC ON)

# SYSTEM keeps our warning flags from applying to code that includes these headers.
target_include_directories(phantomstyle SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(phantomstyle PUBLIC Qt6::Widgets)
