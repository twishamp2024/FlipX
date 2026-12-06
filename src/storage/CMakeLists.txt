qt_add_library(flipx_storage STATIC
    DatabaseManager.h DatabaseManager.cpp
    Repositories.h
    StorageUtils.h
    LibraryRepository.cpp
    ReadingHistoryRepository.cpp
    BookmarkRepository.cpp
    SettingsRepository.cpp
)
target_include_directories(flipx_storage PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(flipx_storage PUBLIC flipx_core Qt6::Core Qt6::Sql)
flipx_configure_target(flipx_storage)
