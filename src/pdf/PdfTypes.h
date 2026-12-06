#pragma once

#include <QColor>
#include <QDateTime>
#include <QList>
#include <QMetaType>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <QString>

#include <vector>

namespace flipx {

// ---------------------------------------------------------------------------
// Coordinate convention used by every public PDF API in FlipX
// ---------------------------------------------------------------------------
// "Normalized page space": x and y in [0,1], origin at the TOP-LEFT of the
// page *as displayed* — i.e. after the page's intrinsic /Rotate and after the
// extra view rotation passed to the call. (0,0) is the top-left pixel of the
// image renderPage() would produce with the same rotation, (1,1) the
// bottom-right. UI code never sees PDF user-space units.
//
// Rotation values are quarter turns clockwise: 0, 1 (90°), 2 (180°), 3 (270°).
// ---------------------------------------------------------------------------

// Geometry and identity of one page (cheap; loaded for all pages on open
// without parsing page content).
struct PdfPage {
    int index = -1;
    QSizeF sizePoints;       // 1/72 inch, *including* intrinsic /Rotate (i.e. as displayed)
    int intrinsicRotation = 0; // the page's own /Rotate in quarter turns

    // Displayed size for an extra view rotation (swaps w/h for odd turns).
    QSizeF displaySize(int viewRotation) const
    {
        return (viewRotation & 1) ? sizePoints.transposed() : sizePoints;
    }
};

struct PdfMetadata {
    QString title;
    QString author;
    QString subject;
    QString keywords;
    QString creator;
    QString producer;
    QDateTime creationDate; // invalid if absent/unparseable
    QDateTime modificationDate;
    int pageCount = 0;
    qint64 fileSize = 0;
    int pdfVersion = 0;     // e.g. 17 for PDF 1.7, 0 if unknown
    bool encrypted = false; // document had a security handler
};

struct PdfLink {
    enum class Kind { Internal, External };
    Kind kind = Kind::Internal;
    QRectF rect;       // normalized page space (see top of file)
    int targetPage = -1; // Internal: destination page index
    QString uri;         // External: URI (never opened automatically)
};

struct PdfOutlineItem {
    QString title;
    int page = -1;  // -1 when the entry has no resolvable destination
    std::vector<PdfOutlineItem> children;
};

struct PdfSearchHit {
    int page = -1;
    int charIndex = -1;
    int charCount = 0;
    QString context;      // ~40 characters either side, whitespace-collapsed
    QList<QRectF> rects;  // normalized page space for the requested rotation
};

enum class SearchFlag {
    None = 0,
    MatchCase = 0x1,
    WholeWord = 0x2,
};
Q_DECLARE_FLAGS(SearchFlags, SearchFlag)
Q_DECLARE_OPERATORS_FOR_FLAGS(SearchFlags)

struct RenderOptions {
    QSize pixelSize;          // exact output size in device pixels (required)
    int viewRotation = 0;     // extra rotation on top of the intrinsic one
    bool annotations = true;  // draw annotation appearance streams (no JS, no forms env)
    bool lcdText = false;
    bool grayscale = false;
    QColor background = Qt::white;
};

} // namespace flipx

Q_DECLARE_METATYPE(flipx::PdfSearchHit)
