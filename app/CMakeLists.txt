# FlipX executable: application shell, resources, platform icons.

# ---------------------------------------------------------------- icon tool
# flipx_icongen renders resources/icons/flipx-app.svg into the platform icon
# formats at build time (the root CMakeLists is not modified for it).
add_subdirectory("${PROJECT_SOURCE_DIR}/tools/icongen" "${CMAKE_BINARY_DIR}/tools/icongen")

# When cross-compiling, point this at a flipx_icongen built for the host.
set(FLIPX_ICONGEN_EXECUTABLE "" CACHE FILEPATH
    "Host flipx_icongen executable (only needed when cross-compiling)")
if(FLIPX_ICONGEN_EXECUTABLE)
    set(_flipx_icongen "${FLIPX_ICONGEN_EXECUTABLE}")
    set(_flipx_icongen_dep "${FLIPX_ICONGEN_EXECUTABLE}")
else()
    set(_flipx_icongen "$<TARGET_FILE:flipx_icongen>")
    set(_flipx_icongen_dep flipx_icongen)
endif()

# The tool links Qt dynamically; make sure Qt's DLLs are found when it runs
# from the build tree (IDE builds do not always have Qt's bin dir in PATH).
set(_flipx_icongen_launcher "")
if(WIN32 AND NOT FLIPX_ICONGEN_EXECUTABLE)
    get_target_property(_flipx_qtcore_location Qt6::Core IMPORTED_LOCATION_RELEASE)
    if(NOT _flipx_qtcore_location)
        get_target_property(_flipx_qtcore_location Qt6::Core LOCATION)
    endif()
    if(_flipx_qtcore_location)
        get_filename_component(_flipx_qt_bin "${_flipx_qtcore_location}" DIRECTORY)
        set(_flipx_icongen_launcher
            "${CMAKE_COMMAND}" -E env --modify "PATH=path_list_prepend:${_flipx_qt_bin}" --)
    endif()
endif()

set(FLIPX_GENERATED_ICONS_DIR "${CMAKE_BINARY_DIR}/generated/icons")
set(_flipx_icon_svg "${PROJECT_SOURCE_DIR}/resources/icons/flipx-app.svg")
set(_flipx_icon_svg_small "${PROJECT_SOURCE_DIR}/resources/icons/flipx-app-small.svg")

set(_flipx_icon_outputs "${FLIPX_GENERATED_ICONS_DIR}/flipx.ico")
foreach(_size 16 20 22 24 32 40 48 64 128 256 512 1024)
    list(APPEND _flipx_icon_outputs "${FLIPX_GENERATED_ICONS_DIR}/flipx-${_size}.png")
endforeach()
set(_flipx_iconset_outputs "")
foreach(_name 16x16 16x16@2x 32x32 32x32@2x 128x128 128x128@2x 256x256 256x256@2x 512x512 512x512@2x)
    list(APPEND _flipx_iconset_outputs "${FLIPX_GENERATED_ICONS_DIR}/flipx.iconset/icon_${_name}.png")
endforeach()
list(APPEND _flipx_icon_outputs ${_flipx_iconset_outputs})

add_custom_command(
    OUTPUT ${_flipx_icon_outputs}
    COMMAND ${_flipx_icongen_launcher} "${_flipx_icongen}"
            --input "${_flipx_icon_svg}"
            --small "${_flipx_icon_svg_small}" --small-max 32
            --output "${FLIPX_GENERATED_ICONS_DIR}"
    DEPENDS ${_flipx_icongen_dep} "${_flipx_icon_svg}" "${_flipx_icon_svg_small}"
    COMMENT "Generating FlipX application icons (.ico, PNG set, iconset)"
    VERBATIM)

set(_flipx_platform_icon_sources "")
if(APPLE)
    set(_flipx_icns "${FLIPX_GENERATED_ICONS_DIR}/flipx.icns")
    add_custom_command(
        OUTPUT "${_flipx_icns}"
        COMMAND iconutil -c icns -o "${_flipx_icns}" "${FLIPX_GENERATED_ICONS_DIR}/flipx.iconset"
        DEPENDS ${_flipx_iconset_outputs}
        COMMENT "Building flipx.icns with iconutil"
        VERBATIM)
    set_source_files_properties("${_flipx_icns}" PROPERTIES
        GENERATED TRUE
        MACOSX_PACKAGE_LOCATION Resources)
    list(APPEND _flipx_platform_icon_sources "${_flipx_icns}")
endif()
add_custom_target(flipx_icons DEPENDS ${_flipx_icon_outputs} ${_flipx_platform_icon_sources})

# ---------------------------------------------------------------- executable
set(_flipx_windows_sources "")
if(WIN32)
    # flipx.rc pulls the version from this header and the icon from
    # FLIPX_GENERATED_ICONS_DIR (both are on the resource include path).
    configure_file(flipx_version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/flipx_version.h" @ONLY)
    set_source_files_properties(flipx.rc PROPERTIES
        OBJECT_DEPENDS "${FLIPX_GENERATED_ICONS_DIR}/flipx.ico;${CMAKE_CURRENT_BINARY_DIR}/generated/flipx_version.h")
    list(APPEND _flipx_windows_sources flipx.rc)
endif()

qt_add_executable(FlipX WIN32 MACOSX_BUNDLE
    main.cpp
    Application.h Application.cpp
    AppState.h AppState.cpp
    CaptureScript.h CaptureScript.cpp
    ${_flipx_windows_sources}
    ${_flipx_platform_icon_sources}
)
add_dependencies(FlipX flipx_icons)

target_compile_definitions(FlipX PRIVATE FLIPX_VERSION="${PROJECT_VERSION}")
if(WIN32)
    target_include_directories(FlipX PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/generated"
        "${FLIPX_GENERATED_ICONS_DIR}")
endif()

target_link_libraries(FlipX PRIVATE
    flipx_uiplugin
    flipx_core flipx_pdf flipx_storage flipx_animation flipx_reader
    flipx_library flipx_platform flipx_audio
    Qt6::Quick Qt6::Qml Qt6::QuickControls2 Qt6::Widgets Qt6::Svg)
flipx_configure_target(FlipX)
flipx_deploy_pdfium(FlipX)

# ---------------------------------------------------------------- resources
# Resolves as :/flipx/icons/<name>.svg (QML: "qrc:/flipx/icons/<name>.svg").
set(_flipx_icon_names
    logo import search bookmark bookmark-filled settings grid list
    chevron-left chevron-right chevron-down chevron-up first-page last-page
    zoom-in zoom-out fit-page fit-width fullscreen fullscreen-exit
    page-single page-double page-scroll thumbnails contents close more trash
    folder rotate copy sun moon library text-select link info warning sort
    check volume file-missing book play back forward edit plus minus
    flipx-app flipx-app-small)
set(_flipx_resource_files "")
foreach(_name IN LISTS _flipx_icon_names)
    list(APPEND _flipx_resource_files "${PROJECT_SOURCE_DIR}/resources/icons/${_name}.svg")
endforeach()
qt_add_resources(FlipX "flipx_resources"
    PREFIX "/flipx"
    BASE "${PROJECT_SOURCE_DIR}/resources"
    FILES ${_flipx_resource_files})

# ---------------------------------------------------------------- macOS
if(APPLE)
    set_target_properties(FlipX PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "FlipX"
        MACOSX_BUNDLE_EXECUTABLE_NAME "FlipX"
        MACOSX_BUNDLE_GUI_IDENTIFIER "app.flipx.FlipX"
        MACOSX_BUNDLE_ICON_FILE "flipx.icns"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_LONG_VERSION_STRING "FlipX ${PROJECT_VERSION}"
        MACOSX_BUNDLE_INFO_STRING "FlipX ${PROJECT_VERSION} - animated PDF book reader"
        MACOSX_BUNDLE_COPYRIGHT "Copyright (c) FlipX contributors")
endif()
