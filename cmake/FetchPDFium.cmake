# FetchPDFium.cmake
#
# Downloads and verifies the pinned PDFium prebuilt for one platform.
#
# Works in two modes:
#   * Script mode:   cmake -DFLIPX_PDFIUM_PLATFORM=win-x64 -P cmake/FetchPDFium.cmake
#   * Include mode:  include(FetchPDFium) then flipx_fetch_pdfium(<platform> <dest>)
#
# The archive is checked against the SHA-256 recorded in
# third_party/pdfium/pdfium.lock.cmake; a mismatch aborts the download.

cmake_minimum_required(VERSION 3.21)

get_filename_component(_flipx_fetch_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
include("${_flipx_fetch_root}/third_party/pdfium/pdfium.lock.cmake")

# Returns the PDFium platform id matching the current build host/target.
function(flipx_pdfium_default_platform out_var)
    set(_arch "${CMAKE_SYSTEM_PROCESSOR}")
    if(NOT _arch)
        set(_arch "${CMAKE_HOST_SYSTEM_PROCESSOR}")
    endif()
    if(NOT _arch)
        # Script mode (-P) does not run project(), so ask the host directly.
        cmake_host_system_information(RESULT _arch QUERY OS_PLATFORM)
    endif()
    string(TOLOWER "${_arch}" _arch)
    if(_arch MATCHES "arm64|aarch64")
        set(_cpu "arm64")
    else()
        set(_cpu "x64")
    endif()

    if(WIN32 OR CMAKE_HOST_WIN32 AND NOT CMAKE_SYSTEM_NAME)
        set(_plat "win-${_cpu}")
    elseif(APPLE OR (CMAKE_HOST_APPLE AND NOT CMAKE_SYSTEM_NAME))
        # A universal binary serves both Apple Silicon and Intel builds.
        set(_plat "mac-univ")
    else()
        set(_plat "linux-${_cpu}")
    endif()
    set(${out_var} "${_plat}" PARENT_SCOPE)
endfunction()

function(flipx_fetch_pdfium platform dest_dir)
    set(_archive "")
    set(_hash "")
    # Each lock entry is "platform;archive;sha"; list flattening turns the
    # whole table into one list, so walk it three items at a time.
    list(LENGTH FLIPX_PDFIUM_ASSETS _n)
    math(EXPR _last "${_n} - 1")
    foreach(_i RANGE 0 ${_last} 3)
        list(GET FLIPX_PDFIUM_ASSETS ${_i} _p)
        if(_p STREQUAL "${platform}")
            math(EXPR _ia "${_i} + 1")
            math(EXPR _ih "${_i} + 2")
            list(GET FLIPX_PDFIUM_ASSETS ${_ia} _archive)
            list(GET FLIPX_PDFIUM_ASSETS ${_ih} _hash)
        endif()
    endforeach()

    if(NOT _archive)
        message(FATAL_ERROR "FlipX: no pinned PDFium asset for platform '${platform}'. "
                            "Known: win-x64 win-arm64 linux-x64 linux-arm64 mac-univ mac-arm64 mac-x64")
    endif()

    set(_download_dir "${dest_dir}/../_downloads")
    set(_file "${_download_dir}/${_archive}")
    file(MAKE_DIRECTORY "${_download_dir}")

    set(_need_download TRUE)
    if(EXISTS "${_file}")
        file(SHA256 "${_file}" _existing)
        if(_existing STREQUAL "${_hash}")
            set(_need_download FALSE)
        endif()
    endif()

    if(_need_download)
        message(STATUS "FlipX: downloading PDFium ${FLIPX_PDFIUM_VERSION} (${_archive})")
        set(_ok FALSE)
        foreach(_attempt RANGE 1 4)
            file(DOWNLOAD "${FLIPX_PDFIUM_BASE_URL}/${_archive}" "${_file}"
                 EXPECTED_HASH SHA256=${_hash}
                 TLS_VERIFY ON
                 INACTIVITY_TIMEOUT 60
                 STATUS _status)
            list(GET _status 0 _code)
            if(_code EQUAL 0)
                set(_ok TRUE)
                break()
            endif()
            list(GET _status 1 _msg)
            message(STATUS "FlipX: PDFium download attempt ${_attempt} failed: ${_msg}")
        endforeach()
        if(NOT _ok)
            file(REMOVE "${_file}")
            message(FATAL_ERROR
                "FlipX: could not download ${FLIPX_PDFIUM_BASE_URL}/${_archive}.\n"
                "Download it manually, place it at ${_file} and re-run CMake.")
        endif()
    endif()

    file(REMOVE_RECURSE "${dest_dir}")
    file(MAKE_DIRECTORY "${dest_dir}")
    file(ARCHIVE_EXTRACT INPUT "${_file}" DESTINATION "${dest_dir}")
    file(WRITE "${dest_dir}/.flipx-pdfium-stamp" "${FLIPX_PDFIUM_TAG}\n${_hash}\n")
    message(STATUS "FlipX: PDFium ${FLIPX_PDFIUM_VERSION} extracted to ${dest_dir}")
endfunction()

# Script mode entry point.
if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    if(NOT FLIPX_PDFIUM_PLATFORM)
        flipx_pdfium_default_platform(FLIPX_PDFIUM_PLATFORM)
    endif()
    flipx_fetch_pdfium("${FLIPX_PDFIUM_PLATFORM}"
                       "${_flipx_fetch_root}/third_party/pdfium/${FLIPX_PDFIUM_PLATFORM}")
endif()
