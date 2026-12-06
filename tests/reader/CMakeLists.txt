# Reader module tests (owned by the reader module).

# Pure logic: spread arithmetic, navigation/history, zoom, list models.
flipx_add_gtest(reader_logic_tests
    SOURCES tst_reader_logic.cpp
    LIBS flipx_reader)

# ReaderController end to end: real PDFs (PdfFixtureBuilder), PDFium,
# renderer, search engine, animation controller, in-memory SQLite storage.
flipx_add_qtest(tst_readercontroller
    SOURCES tst_readercontroller.cpp
    LIBS flipx_reader flipx_storage)
