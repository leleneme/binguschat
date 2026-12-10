# Windows x86-64 from Linux, inside the image from tools/windows/Containerfile: clang-cl and lld-link
# against the MSVC runtime and Windows SDK that xwin put in /opt/xwin, and Qt for MSVC with the Linux
# Qt's host tools.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 10.0)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

set(CMAKE_C_COMPILER clang-cl)
set(CMAKE_CXX_COMPILER clang-cl)
set(CMAKE_LINKER lld-link)
set(CMAKE_AR llvm-lib)
set(CMAKE_RC_COMPILER llvm-rc)
set(CMAKE_MT llvm-mt)
set(CMAKE_OBJDUMP llvm-objdump)

set(BINGUSCHAT_WINDOWS_RUNTIME /opt/vcredist CACHE PATH "Microsoft's C++ runtime DLLs, from the image")

set(binguschat_xwin /opt/xwin)

# xwin has only the release C runtime, which everything uses (/MD); CMake's checks too.
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
set(CMAKE_TRY_COMPILE_CONFIGURATION Release)

set(binguschat_includes "")

foreach(directory crt/include sdk/include/ucrt sdk/include/um sdk/include/shared sdk/include/winrt sdk/include/cppwinrt)
    string(APPEND binguschat_includes " /imsvc ${binguschat_xwin}/${directory}")
endforeach()

# /Brepro: no timestamps in objects and binaries, so the same source gives the same files.
set(CMAKE_C_FLAGS_INIT "/Brepro${binguschat_includes}")
set(CMAKE_CXX_FLAGS_INIT "/Brepro${binguschat_includes}")
set(CMAKE_RC_FLAGS_INIT "-I ${binguschat_xwin}/sdk/include/um -I ${binguschat_xwin}/sdk/include/shared")

set(binguschat_libraries "")

foreach(directory crt/lib/x86_64 sdk/lib/um/x86_64 sdk/lib/ucrt/x86_64)
    string(APPEND binguschat_libraries " /libpath:${binguschat_xwin}/${directory}")
endforeach()

# The PDB is referred to by its name alone, not the build folder's path.
foreach(kind EXE SHARED MODULE)
    set(CMAKE_${kind}_LINKER_FLAGS_INIT "/Brepro /pdbaltpath:%_PDB%${binguschat_libraries}")
endforeach()

set(QT_HOST_PATH /opt/qt/6.12.1/gcc_64)
list(APPEND CMAKE_PREFIX_PATH /opt/qt/6.12.1/msvc2022_64)

# Programs come from the host; libraries, headers and packages from the target's folders.
set(CMAKE_FIND_ROOT_PATH ${binguschat_xwin} /opt/qt/6.12.1/msvc2022_64)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)
