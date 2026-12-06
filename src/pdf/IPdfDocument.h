#pragma once

#include "PdfTypes.h"

#include "core/CancellationToken.h"
#include "core/Result.h"

#include <QImage>
#include <QList>
#include <QString>

#include <memory>
#include <vector>

namespace flipx {

// Abstract PDF document. The only implementation is PdfiumDocument; the rest
// of FlipX depends on this interface alone.
//
// THREADING CONTRACT: every method may be called from any thread. PDFium is
// not thread-safe (not even across different documents), so implementations
// serialise all engine access behind one process-wide lock. Callers must not
// assume calls run concurrently; long work (search, rendering) should be done
// on worker threads so the GUI thread never waits on the lock for long.
//
// LIFETIME: documents are shared via PdfDocumentPtr. Background jobs hold a
// copy, so a document stays alive until its last job has finished.
class IPdfDocument {
public:
    virtual ~IPdfDocument() = default;

    virtual QString filePath() const = 0;
    virtual int pageCount() const = 0;

    // Page geometry, loaded for every page at open time (no content parsing).
    virtual PdfPage page(int index) const = 0;          // index must be valid
    virtual const std::vector<PdfPage>& pages() const = 0;

    virtual PdfMetadata metadata() const = 0;

    // Renders one page into a QImage of exactly options.pixelSize
    // (Format_ARGB32_Premultiplied). Checks the token before and after the
    // PDFium call and returns ErrorCode::Cancelled when cancelled.
    virtual Result<QImage> renderPage(int index, const RenderOptions& options,
                                      const CancellationToken& token = {}) = 0;

    // Table of contents (bookmarks). Empty if the document has none.
    virtual std::vector<PdfOutlineItem> outline() = 0;

    // Link annotations on a page.
    virtual QList<PdfLink> links(int pageIndex, int viewRotation = 0) = 0;

    // ---- text ----
    virtual int charCount(int pageIndex) = 0;
    virtual QString pageText(int pageIndex) = 0;
    virtual QString text(int pageIndex, int start, int count) = 0;
    // Character index nearest to a normalized point, or -1 if none within
    // `tolerance` (normalized units).
    virtual int charIndexAt(int pageIndex, QPointF normalizedPos, int viewRotation,
                            qreal tolerance = 0.01) = 0;
    // Merged line rectangles covering [start, start+count) in normalized space.
    virtual QList<QRectF> textRects(int pageIndex, int start, int count, int viewRotation) = 0;

    // All matches on one page.
    virtual QList<PdfSearchHit> findInPage(int pageIndex, const QString& query, SearchFlags flags,
                                           int viewRotation = 0) = 0;
};

using PdfDocumentPtr = std::shared_ptr<IPdfDocument>;

// Opens PDF files. Never throws; never crashes on malformed input.
class PdfDocumentFactory {
public:
    // Errors: FileNotFound, FileUnreadable, InvalidFormat, PasswordRequired,
    // IncorrectPassword, UnsupportedSecurity, Unknown.
    static Result<PdfDocumentPtr> open(const QString& filePath, const QString& password = {});

    // Cheap check of the header bytes ("%PDF-" within the first 1024 bytes).
    static bool looksLikePdf(const QString& filePath);
};

} // namespace flipx
