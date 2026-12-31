# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme

# The program folder of a Windows release, laid out by `cmake --install`: the executable, Qt's QML
# modules in qml/, the DLLs it, its Qt plugins and the QML modules load (Qt's and
# FFmpeg's), and Microsoft's C++ runtime. DLLs found in none of these folders are Windows' own and
# stay out.

if(DEFINED ENV{VCToolsRedistDir})
    set(binguschat_runtime_default "$ENV{VCToolsRedistDir}x64/Microsoft.VC143.CRT")
else()
    set(binguschat_runtime_default "")
endif()

set(BINGUSCHAT_WINDOWS_RUNTIME "${binguschat_runtime_default}" CACHE PATH
    "Folder of Microsoft's C++ runtime DLLs (Microsoft.VC143.CRT), copied next to the program")

function(binguschat_windows_bundle target)
    if(NOT IS_DIRECTORY "${BINGUSCHAT_WINDOWS_RUNTIME}")
        message(FATAL_ERROR "BINGUSCHAT_WINDOWS_RUNTIME is not a folder: '${BINGUSCHAT_WINDOWS_RUNTIME}'")
    endif()

    set(qt "${QT6_INSTALL_PREFIX}")

    # The plugins the client loads: the platform, the style, image formats (avatars, previews,
    # attachments), SVG icons, and FFmpeg for the camera and screen capture.
    set(plugins
        platforms/qwindows.dll
        styles/qmodernwindowsstyle.dll
        imageformats/qgif.dll
        imageformats/qico.dll
        imageformats/qjpeg.dll
        imageformats/qsvg.dll
        imageformats/qwebp.dll
        iconengines/qsvgicon.dll
        multimedia/ffmpegmediaplugin.dll)

    install(TARGETS ${target} RUNTIME DESTINATION .)

    if(BINGUSCHAT_BUILD_VOICE)
        install(TARGETS binguschat_voice RUNTIME DESTINATION .)
    endif()

    set(modules "")

    foreach(plugin IN LISTS plugins)
        get_filename_component(folder "${plugin}" DIRECTORY)
        install(FILES "${qt}/plugins/${plugin}" DESTINATION "${folder}")
        list(APPEND modules "${qt}/plugins/${plugin}")
    endforeach()

    file(GLOB runtime "${BINGUSCHAT_WINDOWS_RUNTIME}/*.dll")
    install(FILES ${runtime} DESTINATION .)

    set(qt_conf "${CMAKE_CURRENT_BINARY_DIR}/qt.conf")
    file(WRITE "${qt_conf}" "[Paths]\nPrefix = .\nPlugins = .\nQmlImports = qml\n")
    install(FILES "${qt_conf}" DESTINATION .)

    set(directories "${qt}/bin")

    # From Linux, CMake reads the imports with llvm-objdump.
    if(CMAKE_CROSSCOMPILING)
        set(reader "
            set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM windows+pe)
            set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL objdump)
            set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND \"${CMAKE_OBJDUMP}\")")
    else()
        set(reader "")
    endif()

    get_target_property(sources ${target} SOURCE_DIR)

    # Qt's QML modules the target's QML imports, found by qmlimportscanner, each with its plugin.
    install(CODE "
        execute_process(
            COMMAND \"$<TARGET_FILE:Qt6::qmlimportscanner>\"
                -rootPath \"${sources}\" -importPath \"${qt}/qml\"
            OUTPUT_VARIABLE imports
            COMMAND_ERROR_IS_FATAL ANY)

        set(qml_modules \"\")
        string(JSON count LENGTH \"\${imports}\")
        math(EXPR last \"\${count} - 1\")

        foreach(index RANGE \${last})
            string(JSON path ERROR_VARIABLE missing GET \"\${imports}\" \${index} relativePath)

            if(missing OR path STREQUAL \"\")
                continue()
            endif()

            file(GLOB files LIST_DIRECTORIES false \"${qt}/qml/\${path}/*\")
            file(INSTALL \${files} DESTINATION \"\${CMAKE_INSTALL_PREFIX}/qml/\${path}\")

            file(GLOB plugins \"${qt}/qml/\${path}/*.dll\")
            list(APPEND qml_modules \${plugins})
        endforeach()
    ")

    install(CODE "
        ${reader}

        file(GET_RUNTIME_DEPENDENCIES
            EXECUTABLES \"$<TARGET_FILE:${target}>\"
            MODULES ${modules} \${qml_modules}
            DIRECTORIES ${directories}
            RESOLVED_DEPENDENCIES_VAR resolved
            UNRESOLVED_DEPENDENCIES_VAR unresolved)

        file(INSTALL \${resolved} DESTINATION \"\${CMAKE_INSTALL_PREFIX}\")
    ")
endfunction()
