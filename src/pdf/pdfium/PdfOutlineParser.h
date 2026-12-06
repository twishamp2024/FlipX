#pragma once

// PRIVATE to the PDF module. Every function must be called with the PDFium
// lock (PdfiumLock) held.

#include "pdf/PdfTypes.h"

#include <fpdf_doc.h>

#include <QString>

#include <vector>

namespace flipx::pdfium {

// Builds the bookmark tree and resolves destinations/actions.
class PdfOutlineParser {
public:
    static constexpr int kMaxDepth = 64;
    static constexpr int kMaxNodes = 20000;
    static constexpr int kMaxTitleLength = 1024; // characters kept per title

    // Whole outline. Bounded by kMaxDepth / kMaxNodes; bookmark cycles (a
    // sibling or child chain that loops back) are detected and cut.
    static std::vector<PdfOutlineItem> parse(FPDF_DOCUMENT document);

    // Page index of a destination, or -1.
    static int destinationPage(FPDF_DOCUMENT document, FPDF_DEST dest, int pageCount);

    // Page index for a GoTo action, or -1 for anything else (remote GoTo,
    // Launch, JavaScript, ... are ignored for security).
    static int gotoActionPage(FPDF_DOCUMENT document, FPDF_ACTION action, int pageCount);

    // URI of a URI action, or an empty string. Never opened here.
    static QString uriActionTarget(FPDF_DOCUMENT document, FPDF_ACTION action);
};

} // namespace flipx::pdfium
