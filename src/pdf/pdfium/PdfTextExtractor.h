#pragma once

// PRIVATE to the PDF module. Every function must be called with the PDFium
// lock (PdfiumLock) held; the handles passed in are borrowed, not owned.

#include "pdf/PdfTypes.h"
#include "pdf/pdfium/PdfPageGeometry.h"

#include <fpdf_text.h>

#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>

namespace flipx::pdfium {

// Text-page operations on top of FPDF_TEXTPAGE. Character indices are
// PDFium text-page indices (they include the spaces/line breaks PDFium
// synthesises between words and lines).
class PdfTextExtractor {
public:
    static constexpr int kMaxHitsPerPage = 10000;
    static constexpr int kContextChars = 40;

    PdfTextExtractor(FPDF_TEXTPAGE textPage, const PageGeometry& geometry);

    int charCount() const;
    // Text of [start, start+count); clamped to the page. count < 0 means "to the end".
    QString text(int start, int count) const;
    QString fullText() const { return text(0, -1); }

    // Character nearest to a normalized point within `tolerance`, or -1.
    int charIndexAt(QPointF normalizedPos, qreal tolerance) const;

    // Line rectangles (normalized) covering [start, start+count), with
    // adjacent fragments on the same line merged.
    QList<QRectF> rects(int start, int count) const;

    // All matches of `query` on the page.
    QList<PdfSearchHit> find(int pageIndex, const QString& query, SearchFlags flags) const;

    // Whitespace-collapsed context around [start, start+count).
    QString context(int start, int count) const;

private:
    FPDF_TEXTPAGE m_text;
    const PageGeometry& m_geometry;
};

// Merges consecutive rects (normalized) that sit on the same text line and
// touch/overlap along it. `horizontalLines` tells whether lines run along x
// (rotation 0/180) or along y (rotation 90/270).
QList<QRectF> mergeLineRects(const QList<QRectF>& rects, bool horizontalLines);

} // namespace flipx::pdfium
