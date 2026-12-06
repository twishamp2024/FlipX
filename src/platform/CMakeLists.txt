qt_add_library(flipx_platform STATIC
    PlatformServices.h PlatformServices.cpp
)
if(WIN32)
    target_sources(flipx_platform PRIVATE PlatformServices_win.cpp)
    target_link_libraries(flipx_platform PRIVATE dwmapi)
else()
    target_sources(flipx_platform PRIVATE PlatformServices_generic.cpp)
endif()
target_include_directories(flipx_platform PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(flipx_platform PUBLIC flipx_core flipx_pdf Qt6::Core Qt6::Gui Qt6::Quick)
# Versions shown in the About page. FLIPX_PDFIUM_VERSION comes from
# third_party/pdfium/pdfium.lock.cmake (e.g. "160.0.8193.0").
if(NOT FLIPX_PDFIUM_VERSION)
    set(_flipx_pdfium_version "unknown")
else()
    set(_flipx_pdfium_version "${FLIPX_PDFIUM_VERSION}")
endif()
target_compile_definitions(flipx_platform PRIVATE
    FLIPX_PDFIUM_VERSION="${_flipx_pdfium_version}"
    FLIPX_APP_VERSION="${PROJECT_VERSION}")
flipx_configure_target(flipx_platform)
