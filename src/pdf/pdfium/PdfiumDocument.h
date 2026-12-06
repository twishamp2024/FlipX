#pragma once

// PRIVATE to the PDF module: the only IPdfDocument implementation.

#include "pdf/IPdfDocument.h"
#include "pdf/pdfium/PdfiumLibrary.h"

#include <fpdf_text.h>
#include <fpdfview.h>

#include <QFile>

#include <memory>
#include <optional>
#include <vector>

namespace flipx::pdfium {

class PageGeometry;

// IPdfDocument on top of PDFium.
//
// * The file is read through FPDF_LoadCustomDocument from a QFile that stays
//   open for the document's lifetime (Unicode paths on Windows, no full copy
//   in memory).
// * Page sizes/metadata are cached at open; everything else is computed on
//   demand with the process-wide PDFium lock held.
// * A small LRU of loaded FPDF_PAGE/FPDF_TEXTPAGE handles (kPageCacheSize)
//   keeps selection drags and search from re-parsing pages. It is only
//   touched with the lock held.
class PdfiumDocument final : public IPdfDocument {
public:
    static constexpr int kPageCacheSize = 4;
    static constexpr int kMaxRenderSide = 16384;
    static constexpr qint64 kMaxRenderPixels = 256LL * 1000 * 1000;
    static constexpr int kMaxLinksPerPage = 10000;

    static Result<PdfDocumentPtr> open(const QString& filePath, const QString& password);

    ~PdfiumDocument() override;
    PdfiumDocument(const PdfiumDocument&) = delete;
    PdfiumDocument& operator=(const PdfiumDocument&) = delete;

    QString filePath() const override { return m_filePath; }
    int pageCount() const override { return int(m_pages.size()); }
    PdfPage page(int index) const override;
    const std::vector<PdfPage>& pages() const override { return m_pages; }
    PdfMetadata metadata() const override { return m_metadata; }

    Result<QImage> renderPage(int index, const RenderOptions& options, const CancellationToken& token = {}) override;

    std::vector<PdfOutlineItem> outline() override;
    QList<PdfLink> links(int pageIndex, int viewRotation = 0) override;

    int charCount(int pageIndex) override;
    QString pageText(int pageIndex) override;
    QString text(int pageIndex, int start, int count) override;
    int charIndexAt(int pageIndex, QPointF normalizedPos, int viewRotation, qreal tolerance = 0.01) override;
    QList<QRectF> textRects(int pageIndex, int start, int count, int viewRotation) override;
    QList<PdfSearchHit> findInPage(int pageIndex, const QString& query, SearchFlags flags,
                                   int viewRotation = 0) override;

private:
    struct CachedPage {
        int index = -1;
        FPDF_PAGE page = nullptr;
        FPDF_TEXTPAGE text = nullptr;
        quint64 lastUse = 0;
    };

    explicit PdfiumDocument(QString filePath);

    // All of the following require the PDFium lock.
    Result<void> load(const QString& password);
    void readPageGeometry();
    void readMetadata();
    CachedPage* cachedPage(int index);         // loads on miss; nullptr on failure
    FPDF_TEXTPAGE cachedTextPage(int index);   // loads on miss; nullptr on failure
    void closeCachedPage(CachedPage& entry);
    void closeAllCachedPages();
    QString metaText(const char* tag) const;

    bool validIndex(int index) const { return index >= 0 && index < int(m_pages.size()); }

    static int getBlock(void* param, unsigned long position, unsigned char* buffer, unsigned long size);

    // Declared first so it is destroyed last: keeps PDFium alive until the
    // document handle has been closed.
    std::shared_ptr<PdfiumLibrary> m_library;

    QString m_filePath;
    QFile m_file;
    FPDF_FILEACCESS m_access{};
    FPDF_DOCUMENT m_document = nullptr;

    std::vector<PdfPage> m_pages;
    PdfMetadata m_metadata;

    // Lock-protected mutable state.
    std::vector<CachedPage> m_cache;
    quint64 m_useCounter = 0;
    std::optional<std::vector<PdfOutlineItem>> m_outline;
};

// Parses a PDF date string ("D:YYYYMMDDHHmmSSOHH'mm'", every field after the
// year optional). Returns an invalid QDateTime when unparseable.
QDateTime parsePdfDate(const QString& value);

} // namespace flipx::pdfium
