#pragma once

#include "animation/PageImageSource.h"
#include "animation/PageTextureCache.h"
#include "pdf/PdfRenderer.h"

#include <QHash>
#include <QPointer>
#include <QSet>

namespace flipx {

// Bridges the PDF renderer and the page cache to the book view.
//
// Pipeline: PDFium document -> PdfRenderer worker -> QImage -> PageTextureCache
//           -> PageCurlItem (uploads to a GPU texture once per image).
//
// * image() returns the best cached image immediately and schedules a render
//   at the requested size (bucketed up to multiples of 64 px wide so small
//   resizes/zoom steps reuse renders).
// * Visible requests outrank adjacent/prefetch ones; when the visible spread
//   changes, prefetch jobs for pages that are no longer near are cancelled.
// * setVisiblePages() pins pages in the cache and drives prefetching of
//   `prerenderDistance` spreads either side (if background prerender is on).
class PageManager : public PageImageSource {
    Q_OBJECT
public:
    PageManager(PdfRenderer* renderer, PageTextureCache* cache, QObject* parent = nullptr);
    ~PageManager() override;

    // Drops all pending work and cached images of the previous document.
    void setDocument(PdfDocumentPtr document, quint64 documentId);
    PdfDocumentPtr document() const { return m_document; }
    quint64 documentId() const { return m_documentId; }

    void setViewRotation(int quarterTurns); // emits sourceReset()
    int viewRotation() const { return m_rotation; }

    // Pages currently on screen plus the pages to prefetch (already ordered
    // by priority by the caller: next spread first, then previous, ...).
    void setVisiblePages(const QList<int>& visible, const QList<int>& prefetch, QSize pixelSizeHint);
    void setPrefetchEnabled(bool enabled) { m_prefetchEnabled = enabled; }

    // PageImageSource
    int pageCount() const override;
    QSizeF pageSize(int page) const override;
    QImage image(int page, QSize desiredPixelSize, ImageUrgency urgency) override;

    static int bucketWidth(int width); // round up to a multiple of 64, min 64

    // Largest image edge / pixel count PageManager ever asks the renderer for.
    static constexpr int kMaxEdge = 8192;
    static constexpr qint64 kMaxPixels = 40ll * 1000 * 1000;
    // Pixel size actually rendered for `page` when `desiredWidth` is asked:
    // bucketed width, aspect-correct height, clamped to kMaxEdge/kMaxPixels.
    QSize renderSize(int page, int desiredWidth) const;
    int pendingJobCount() const { return int(m_jobs.size()); }

private:
    struct Job {
        int page = -1;
        int width = 0;
        RenderPriority priority = RenderPriority::Visible;
    };

    void onRendered(quint64 jobId, quint64 documentId, int page, QSize size, int rotation, const QImage& image);
    void onFailed(quint64 jobId, quint64 documentId, int page, const QString& message);
    void schedule(int page, QSize pixelSize, RenderPriority priority);
    void cancelAllJobs();
    void forgetJob(quint64 jobId);

    QPointer<PdfRenderer> m_renderer;
    PageTextureCache* m_cache;
    PdfDocumentPtr m_document;
    quint64 m_documentId = 0;
    int m_rotation = 0;
    bool m_prefetchEnabled = true;
    QHash<quint64, Job> m_jobs;              // jobId -> job
    QHash<int, QSet<int>> m_requestedWidths; // page -> widths requested/in flight
    QSet<int> m_failed;                      // pages that failed to render
};

} // namespace flipx
