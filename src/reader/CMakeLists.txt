qt_add_library(flipx_reader STATIC
    ReadingLayout.h ReadingLayout.cpp
    NavigationController.h NavigationController.cpp
    ZoomController.h ZoomController.cpp
    PageManager.h PageManager.cpp
    PdfImageProvider.h PdfImageProvider.cpp
    ReaderModels.h OutlineModel.cpp SearchResultsModel.cpp BookmarkModel.cpp
    ReaderController.h ReaderController.cpp
)
target_include_directories(flipx_reader PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(flipx_reader
    PUBLIC flipx_core flipx_pdf flipx_storage flipx_animation
           Qt6::Core Qt6::Gui Qt6::Quick Qt6::Concurrent)
flipx_configure_target(flipx_reader)
