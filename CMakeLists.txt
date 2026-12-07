cmake_minimum_required(VERSION 3.25)
# MSVC runtime checks as a target property, so the knapsack can drop them (src/core/CMakeLists.txt).
if(POLICY CMP0184)
    cmake_policy(SET CMP0184 NEW)
endif()
project(giga-strata VERSION 0.2.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# exe, test exes and the macdeployqt output share one folder (docs/03 section 5)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# system_info_macos.mm (section 4/5 of the mac plan) needs Objective-C++.
if(APPLE)
    enable_language(OBJCXX)
    # Qt 6.8.3's FindWrapOpenGL links "-framework AGL", which macOS 26+ SDKs no longer ship (the
    # runtime framework is a stub with no binary). FindWrapOpenGL returns early when this imported
    # target already exists, so seed it with OpenGL only (mac plan OPEN QUESTION 2).
    if(NOT TARGET WrapOpenGL::WrapOpenGL)
        find_package(OpenGL REQUIRED)
        add_library(WrapOpenGL::WrapOpenGL INTERFACE IMPORTED)
        target_link_libraries(WrapOpenGL::WrapOpenGL INTERFACE OpenGL::GL)
    endif()
endif()

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Widgets Concurrent Svg Test)
qt_standard_project_setup(REQUIRES 6.8)
# Every QML module lands under one import root at its URI path, so qmllint over src/ui finds
# GigaStrata.App (R9: qmllint must be clean).
set(QT_QML_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml)

# R32: warnings are errors in project code; Qt headers (angle-bracket includes) stay silent.
# MSVC uses /W4 /WX; Apple clang / GCC use -Wall -Werror (Qt's include dirs are imported as
# SYSTEM, the analog of /external:W0). Kept as staged gates: -Wextra is widened in once the
# tree is clean (mac plan section 3.1).
if(MSVC)
    function(giga_strata_warnings target)
        target_compile_options(${target} PRIVATE /W4 /WX /permissive- /utf-8 /external:anglebrackets /external:W0)
        target_compile_definitions(${target} PRIVATE QT_NO_CAST_FROM_ASCII QT_NO_NARROWING_CONVERSIONS_IN_CONNECT
                                                     NOMINMAX WIN32_LEAN_AND_MEAN)
    endfunction()
else()
    function(giga_strata_warnings target)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
        target_compile_definitions(${target} PRIVATE QT_NO_CAST_FROM_ASCII QT_NO_NARROWING_CONVERSIONS_IN_CONNECT)
    endfunction()
endif()

enable_testing()
add_subdirectory(src)
add_subdirectory(tests)
