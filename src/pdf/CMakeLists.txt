qt_add_library(flipx_pdf STATIC
    PdfTypes.h
    IPdfDocument.h
    PdfRenderer.h PdfRenderer.cpp
    PdfSearchEngine.h PdfSearchEngine.cpp
    pdfium/PdfiumLibrary.h pdfium/PdfiumLibrary.cpp
    pdfium/PdfPageGeometry.h pdfium/PdfPageGeometry.cpp
    pdfium/PdfiumDocument.h pdfium/PdfiumDocument.cpp
    pdfium/PdfOutlineParser.h pdfium/PdfOutlineParser.cpp
    pdfium/PdfTextExtractor.h pdfium/PdfTextExtractor.cpp
    pdfium/PdfDocumentFactory.cpp
)
target_include_directories(flipx_pdf PUBLIC ${PROJECT_SOURCE_DIR}/src)
# PDFium is a private dependency: no PDFium type appears in public headers.
target_link_libraries(flipx_pdf
    PUBLIC flipx_core Qt6::Core Qt6::Gui
    PRIVATE FlipX::PDFium Qt6::Concurrent)
target_compile_definitions(flipx_pdf PRIVATE FLIPX_PDFIUM_VERSION="${FLIPX_PDFIUM_VERSION}")
flipx_configure_target(flipx_pdf)
