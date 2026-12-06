# FlipXPackaging.cmake — install layout, Qt deployment and CPack.
#
#   cmake --install <build> --prefix <dir>     self-contained install tree
#   cmake --build <build> --target package    platform package (CPack)
#
# Layouts
#   Windows : <prefix>/bin/FlipX.exe + Qt/runtime DLLs + plugins (windeployqt)
#   macOS   : <prefix>/FlipX.app (macdeployqt; PDFium in Contents/Frameworks)
#   Linux   : <prefix>/bin/FlipX, <prefix>/lib/libpdfium.so, desktop file, icons
#             (AppImage: packaging/linux/build-appimage.sh)

include(GNUInstallDirs)

set(_flipx_generated_icons "${CMAKE_BINARY_DIR}/generated/icons")

# ---------------------------------------------------------------- binaries
if(APPLE)
    install(TARGETS FlipX BUNDLE DESTINATION .)
    install(FILES "${FLIPX_PDFIUM_RUNTIME}" DESTINATION "FlipX.app/Contents/Frameworks")
    set_target_properties(FlipX PROPERTIES
        INSTALL_RPATH "@executable_path/../Frameworks"
        BUILD_WITH_INSTALL_RPATH OFF)
    set(_flipx_license_dest "FlipX.app/Contents/Resources/licenses")
elseif(WIN32)
    install(TARGETS FlipX RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES "${FLIPX_PDFIUM_RUNTIME}" DESTINATION ${CMAKE_INSTALL_BINDIR})
    set(_flipx_license_dest "licenses")
else()
    install(TARGETS FlipX RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES "${FLIPX_PDFIUM_RUNTIME}" DESTINATION ${CMAKE_INSTALL_LIBDIR})
    set_target_properties(FlipX PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
    install(FILES "${PROJECT_SOURCE_DIR}/packaging/linux/io.github.flipx.FlipX.desktop"
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES "${PROJECT_SOURCE_DIR}/packaging/linux/io.github.flipx.FlipX.metainfo.xml"
            DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
    foreach(_size 16 32 48 64 128 256 512)
        install(FILES "${_flipx_generated_icons}/flipx-${_size}.png"
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${_size}x${_size}/apps
                RENAME io.github.flipx.FlipX.png
                OPTIONAL)
    endforeach()
    install(FILES "${PROJECT_SOURCE_DIR}/resources/icons/flipx-app.svg"
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
            RENAME io.github.flipx.FlipX.svg)
    set(_flipx_license_dest "${CMAKE_INSTALL_DATADIR}/licenses/flipx")
endif()

# ---------------------------------------------------------------- licenses
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/THIRD_PARTY_LICENSES.md"
        DESTINATION "${_flipx_license_dest}")
if(EXISTS "${FLIPX_PDFIUM_DIR}/licenses")
    install(DIRECTORY "${FLIPX_PDFIUM_DIR}/licenses/" DESTINATION "${_flipx_license_dest}/pdfium")
endif()
# Qt's LGPLv3 text: MSYS2 keeps it under share/licenses, the Qt installer
# under <Qt>/../../Licenses.
foreach(_qt_lgpl
        "${QT6_INSTALL_PREFIX}/share/licenses/qt6-base/LGPL-3.0-only.txt"
        "${QT6_INSTALL_PREFIX}/../../Licenses/LICENSE.LGPL3"
        "${QT6_INSTALL_PREFIX}/LICENSES/LGPL-3.0-only.txt")
    if(EXISTS "${_qt_lgpl}")
        install(FILES "${_qt_lgpl}" DESTINATION "${_flipx_license_dest}/qt" RENAME LICENSE.LGPL3)
        break()
    endif()
endforeach()

# ---------------------------------------------------------------- Qt deploy
# QSoundEffect plays through QAudioSink (part of the Qt6Multimedia library),
# so the multimedia *backend* plugins (FFmpeg/WMF) are not needed — skipping
# them keeps the package ~100 MB smaller.
#
# The QML module lives in the static library flipx_ui, not in the FlipX
# target itself, so Qt's deploy script would not scan it for imports and
# would ship no QML modules at all (QtQuick, Controls, ...). Point the deploy
# tool at the QML sources explicitly. qmltooling (the QML debugger) is not
# shipped.
if(WIN32)
    # qt_generate_deploy_qml_app_script writes DEPLOY_TOOL_OPTIONS into the
    # script unquoted, which splits a source path containing spaces. Write
    # the windeployqt call ourselves with each argument quoted. windeployqt
    # resolves the QML imports itself from --qmldir.
    qt_generate_deploy_script(
        TARGET FlipX
        OUTPUT_SCRIPT _flipx_deploy_script
        CONTENT "
qt6_deploy_runtime_dependencies(
    EXECUTABLE [[$<TARGET_FILE:FlipX>]]
    GENERATE_QT_CONF
    DEPLOY_TOOL_OPTIONS
        --qmldir [[${PROJECT_SOURCE_DIR}/qml]]
        --skip-plugin-types multimedia,qmltooling
        --no-translations)
")
else()
    set(_flipx_deploy_options "")
    if(APPLE)
        # Not verified on macOS. Like the Windows case above, Qt writes this
        # option unquoted, so the source path must not contain spaces.
        set(_flipx_deploy_options DEPLOY_TOOL_OPTIONS "-qmldir=${PROJECT_SOURCE_DIR}/qml")
    endif()
    # Linux: the AppImage script passes the QML sources to linuxdeploy-plugin-qt
    # (QML_SOURCES_PATHS); the plain TGZ relies on Qt's generic deployment.
    qt_generate_deploy_qml_app_script(
        TARGET FlipX
        OUTPUT_SCRIPT _flipx_deploy_script
        NO_UNSUPPORTED_PLATFORM_ERROR
        ${_flipx_deploy_options})
endif()
install(SCRIPT "${_flipx_deploy_script}")

# windeployqt copies Qt itself but not the non-Qt DLLs a MinGW/MSYS2 build of
# Qt depends on (ICU, zstd, freetype, harfbuzz, ...). Resolve them from the
# toolchain's bin directory and copy them next to FlipX.exe.
if(WIN32 AND MINGW)
    get_filename_component(_flipx_mingw_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    install(CODE "
        # CMake 4.x: match the regexes below against normalized (forward-slash) paths.
        if(POLICY CMP0207)
            cmake_policy(SET CMP0207 NEW)
        endif()
        set(_bin \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}\")
        # FlipX only uses the SQLite driver; the other SQL drivers would
        # pull in client libraries (MariaDB, PostgreSQL, ...).
        file(GLOB _unused_sql_drivers \"\${CMAKE_INSTALL_PREFIX}/share/qt6/plugins/sqldrivers/*.dll\")
        list(FILTER _unused_sql_drivers EXCLUDE REGEX \"/qsqlite[^/]*[.]dll$\")
        if(_unused_sql_drivers)
            file(REMOVE \${_unused_sql_drivers})
        endif()
        # Scan every deployed module, not only bin/: plugins and QML module
        # plugins under share/qt6 have their own dependencies (qsqlite needs
        # libsqlite3, image formats need libjpeg/libpng, ...).
        file(GLOB_RECURSE _modules \"\${CMAKE_INSTALL_PREFIX}/*.dll\")
        file(GET_RUNTIME_DEPENDENCIES
            EXECUTABLES \"\${_bin}/FlipX.exe\"
            LIBRARIES \${_modules}
            DIRECTORIES \"${_flipx_mingw_bin}\" \"\${_bin}\"
            PRE_EXCLUDE_REGEXES \"^api-ms-.*\" \"^ext-ms-.*\"
            POST_INCLUDE_REGEXES \"^${_flipx_mingw_bin}/.*\"
            POST_EXCLUDE_REGEXES \".*\"
            RESOLVED_DEPENDENCIES_VAR _deps
            UNRESOLVED_DEPENDENCIES_VAR _missing)
        foreach(_dep IN LISTS _deps)
            get_filename_component(_name \"\${_dep}\" NAME)
            if(NOT EXISTS \"\${_bin}/\${_name}\")
                message(STATUS \"FlipX deploy: \${_name}\")
                file(COPY \"\${_dep}\" DESTINATION \"\${_bin}\")
            endif()
        endforeach()
    ")
endif()

# ---------------------------------------------------------------- CPack
set(CPACK_PACKAGE_NAME "FlipX")
set(CPACK_PACKAGE_VENDOR "FlipX")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "FlipX — an animated PDF book reader")
set(CPACK_PACKAGE_HOMEPAGE_URL "${PROJECT_HOMEPAGE_URL}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "FlipX")
set(CPACK_PACKAGE_EXECUTABLES "FlipX" "FlipX")
set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/LICENSE")
set(CPACK_STRIP_FILES ON)

if(WIN32)
    set(CPACK_PACKAGE_FILE_NAME "FlipX-${PROJECT_VERSION}-windows-x64")
    set(CPACK_GENERATOR "ZIP")
    find_program(FLIPX_ISCC NAMES iscc ISCC
                 PATHS "$ENV{ProgramFiles\(x86\)}/Inno Setup 6" "$ENV{ProgramFiles}/Inno Setup 6")
    if(FLIPX_ISCC)
        list(APPEND CPACK_GENERATOR "INNOSETUP")
        set(CPACK_INNOSETUP_EXECUTABLE "${FLIPX_ISCC}")
    endif()
    set(CPACK_INNOSETUP_ICON_FILE "${_flipx_generated_icons}/flipx.ico")
    set(CPACK_INNOSETUP_SETUP_AppId "{{5E0F8A61-4C1B-4F7B-9C2E-7A1D3B6F0F11}")
    set(CPACK_INNOSETUP_RUN_EXECUTABLES "FlipX")
    set(CPACK_INNOSETUP_CREATE_UNINSTALL_LINK ON)
    set(CPACK_INNOSETUP_USE_MODERN_WIZARD ON)
    set(CPACK_INNOSETUP_ARCHITECTURE x64)
    # Registers FlipX in "Open with" for PDFs without hijacking the default.
    set(CPACK_INNOSETUP_EXTRA_SCRIPTS "${PROJECT_SOURCE_DIR}/packaging/windows/file-association.iss")
elseif(APPLE)
    set(CPACK_PACKAGE_FILE_NAME "FlipX-${PROJECT_VERSION}-macos-universal")
    set(CPACK_GENERATOR "DragNDrop")
    set(CPACK_DMG_VOLUME_NAME "FlipX")
else()
    set(CPACK_PACKAGE_FILE_NAME "FlipX-${PROJECT_VERSION}-linux-${CMAKE_SYSTEM_PROCESSOR}")
    set(CPACK_GENERATOR "TGZ")
endif()

include(CPack)
