qt_add_library(flipx_library STATIC
    BookMetadata.h BookMetadata.cpp
    LibraryManager.h LibraryManager.cpp
    LibraryRoles.h LibraryRoles.cpp
    RecentBooksManager.cpp
    ImportController.h ImportController.cpp
)
target_include_directories(flipx_library PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(flipx_library
    PUBLIC flipx_core flipx_pdf flipx_storage Qt6::Core Qt6::Gui Qt6::Concurrent)
flipx_configure_target(flipx_library)
