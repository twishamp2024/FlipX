qt_add_library(flipx_core STATIC
    Result.h Result.cpp
    CancellationToken.h
    AppPaths.h AppPaths.cpp
    Logger.h Logger.cpp
    ISettingsStore.h
    AppSettings.h AppSettings.cpp
)
target_include_directories(flipx_core PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(flipx_core PUBLIC Qt6::Core Qt6::Gui)
flipx_configure_target(flipx_core)
