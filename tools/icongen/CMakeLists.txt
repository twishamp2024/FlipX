# flipx_icongen — host tool that renders the SVG application icon into the
# platform icon formats (Windows .ico, macOS .iconset, Linux hicolor PNGs).
#
# Included from app/CMakeLists.txt (the root CMakeLists is not touched):
#   add_subdirectory("${PROJECT_SOURCE_DIR}/tools/icongen" "${CMAKE_BINARY_DIR}/tools/icongen")
#
# Only Qt Core, Gui and Svg are needed; it never creates a window, so it runs
# on headless build machines without a platform plugin.
qt_add_executable(flipx_icongen
    main.cpp
    IconWriter.h IconWriter.cpp
)
target_link_libraries(flipx_icongen PRIVATE Qt6::Core Qt6::Gui Qt6::Svg)
set_target_properties(flipx_icongen PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF)
flipx_configure_target(flipx_icongen)
