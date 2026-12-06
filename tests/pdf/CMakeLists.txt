# Tests for the PDF engine (flipx_pdf).

# Public-API behaviour: opening, errors, geometry, rendering, text, search,
# metadata, encryption, outline, links, concurrency.
flipx_add_gtest(tst_pdfdocument
    SOURCES tst_pdfdocument.cpp
    LIBS flipx_pdf)

# Private helpers of the PDFium backend (date parsing, rect merging, library
# lifetime) and the fixture generator itself. Needs the PDFium headers
# because the private headers include them.
flipx_add_gtest(tst_pdfinternals
    SOURCES tst_pdfinternals.cpp
    LIBS flipx_pdf FlipX::PDFium)

# QObject/signal based components.
flipx_add_qtest(tst_pdfrenderer
    SOURCES tst_pdfrenderer.cpp
    LIBS flipx_pdf)

flipx_add_qtest(tst_pdfsearchengine
    SOURCES tst_pdfsearchengine.cpp
    LIBS flipx_pdf)
