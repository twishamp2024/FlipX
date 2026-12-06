# PDFium.cmake — exposes the pinned PDFium prebuilt as the imported target
# FlipX::PDFium and provides flipx_deploy_pdfium(<target>) to place the shared
# library next to an executable.
#
# Options:
#   FLIPX_PDFIUM_DIR        Use an existing PDFium tree (include/, lib/, bin/).
#   FLIPX_PDFIUM_PLATFORM   Override the platform id (win-x64, mac-univ, ...).
#   FLIPX_FETCH_PDFIUM      Download the pinned archive when missing (ON).

include("${CMAKE_CURRENT_LIST_DIR}/FetchPDFium.cmake")

option(FLIPX_FETCH_PDFIUM "Download the pinned PDFium prebuilt if it is missing" ON)

if(NOT FLIPX_PDFIUM_PLATFORM)
    flipx_pdfium_default_platform(FLIPX_PDFIUM_PLATFORM)
endif()
set(FLIPX_PDFIUM_PLATFORM "${FLIPX_PDFIUM_PLATFORM}" CACHE STRING "PDFium platform id")

if(NOT FLIPX_PDFIUM_DIR)
    set(FLIPX_PDFIUM_DIR "${PROJECT_SOURCE_DIR}/third_party/pdfium/${FLIPX_PDFIUM_PLATFORM}")
endif()

if(NOT EXISTS "${FLIPX_PDFIUM_DIR}/include/fpdfview.h")
    if(FLIPX_FETCH_PDFIUM)
        flipx_fetch_pdfium("${FLIPX_PDFIUM_PLATFORM}" "${FLIPX_PDFIUM_DIR}")
    else()
        message(FATAL_ERROR
            "FlipX: PDFium not found in ${FLIPX_PDFIUM_DIR}.\n"
            "Run: cmake -DFLIPX_PDFIUM_PLATFORM=${FLIPX_PDFIUM_PLATFORM} -P cmake/FetchPDFium.cmake\n"
            "or configure with -DFLIPX_FETCH_PDFIUM=ON.")
    endif()
endif()

set(_pdfium_inc "${FLIPX_PDFIUM_DIR}/include")
add_library(FlipX::PDFium SHARED IMPORTED GLOBAL)

if(WIN32)
    set(_pdfium_dll "${FLIPX_PDFIUM_DIR}/bin/pdfium.dll")
    # The archive ships an MSVC import library. GNU ld (MinGW) understands
    # the short import format as well, so the same file serves both toolchains.
    set(_pdfium_implib "${FLIPX_PDFIUM_DIR}/lib/pdfium.dll.lib")
    if(NOT EXISTS "${_pdfium_dll}" OR NOT EXISTS "${_pdfium_implib}")
        message(FATAL_ERROR "FlipX: incomplete PDFium tree in ${FLIPX_PDFIUM_DIR}")
    endif()
    set_target_properties(FlipX::PDFium PROPERTIES
        IMPORTED_LOCATION "${_pdfium_dll}"
        IMPORTED_IMPLIB   "${_pdfium_implib}")
    set(FLIPX_PDFIUM_RUNTIME "${_pdfium_dll}")
elseif(APPLE)
    set(_pdfium_lib "${FLIPX_PDFIUM_DIR}/lib/libpdfium.dylib")
    set_target_properties(FlipX::PDFium PROPERTIES
        IMPORTED_LOCATION "${_pdfium_lib}"
        IMPORTED_SONAME   "@rpath/libpdfium.dylib")
    set(FLIPX_PDFIUM_RUNTIME "${_pdfium_lib}")
else()
    set(_pdfium_lib "${FLIPX_PDFIUM_DIR}/lib/libpdfium.so")
    set_target_properties(FlipX::PDFium PROPERTIES
        IMPORTED_LOCATION "${_pdfium_lib}"
        IMPORTED_SONAME   "libpdfium.so")
    set(FLIPX_PDFIUM_RUNTIME "${_pdfium_lib}")
endif()

# PDFium headers are third-party: mark them SYSTEM so our warning flags
# never fire inside them.
set_target_properties(FlipX::PDFium PROPERTIES
    INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${_pdfium_inc}"
    INTERFACE_INCLUDE_DIRECTORIES        "${_pdfium_inc}")

file(STRINGS "${FLIPX_PDFIUM_DIR}/VERSION" _pdfium_version_lines)
message(STATUS "FlipX: using PDFium from ${FLIPX_PDFIUM_DIR}")

# Copies the PDFium runtime next to <target>'s binary after every build so
# executables and tests run straight from the build tree.
function(flipx_deploy_pdfium target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${FLIPX_PDFIUM_RUNTIME}" "$<TARGET_FILE_DIR:${target}>"
        VERBATIM)
endfunction()
