cmake_minimum_required(VERSION 3.21)

project(FlipX
    VERSION 1.0.0
    DESCRIPTION "Animated PDF book reader"
    HOMEPAGE_URL "https://github.com/flipx-reader/flipx"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTOMOC ON)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

option(FLIPX_BUILD_TESTS "Build the FlipX unit tests" ON)
option(FLIPX_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS
    Core Gui Quick Qml QuickControls2 Widgets Multimedia Sql Concurrent Svg ShaderTools)

qt_standard_project_setup(REQUIRES 6.5)
# Explicit QML module imports only; avoid QML engine guessing paths.
qt_policy(SET QTP0001 NEW)
if(QT_KNOWN_POLICY_QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()

include(FlipXCompilerSettings)
include(PDFium)

add_subdirectory(src)
add_subdirectory(qml)
add_subdirectory(app)
add_subdirectory(tools/samplebook)

if(FLIPX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

include(FlipXPackaging)
