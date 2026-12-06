qt_add_library(flipx_audio STATIC
    PageTurnSound.h PageTurnSound.cpp
)
target_include_directories(flipx_audio PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(flipx_audio PUBLIC flipx_core Qt6::Core Qt6::Multimedia)
flipx_configure_target(flipx_audio)
