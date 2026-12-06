# Storage module tests (owned by the storage module).

# SQLite schema, migrations and repositories.
flipx_add_gtest(storage_tests
    SOURCES tst_storage.cpp
    LIBS flipx_storage flipx_core)

# AppSettings validation, signals and persistence (in-memory and SQLite).
flipx_add_qtest(tst_appsettings
    SOURCES tst_appsettings.cpp
    LIBS flipx_core flipx_storage)
