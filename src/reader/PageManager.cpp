#include "PageManager.h"

#include "core/Logger.h"

#include <algorithm>
#include <cmath>

namespace flipx {

namespace {

RenderPriority toPriority(ImageUrgency urgency)
{
    switch (urgency) {
    case ImageUrgency::Visible: return RenderPriority::Visible;
    case ImageUrgency::Adjacent: return RenderPriority::Adjacent;
    case ImageUrgency::Prefetch: return RenderPriority::Prefetch;
    }
    return RenderPriority::Visible;
}

// Number of leading prefetch entries treated as "adjacent" (the next and the
// previous spread in double-page mode: 2 + 2 pages).
constexpr int kAdjacentEntries = 4;
// Width used when a caller asks for an image without a usable size.
constexpr int kDefaultWidth = 512;

} // namespace

PageManager::PageManager(PdfRenderer* renderer, PageTextureCache* cache, QObject* parent)
    : PageImageSource(parent), m_renderer(renderer), m_cache(cache)
{
    if (m_renderer) {
        connect(m_renderer, &PdfRenderer::pageRendered, this, &PageManager::onRendered);
        connect(m_renderer, &PdfRenderer::renderFailed, this, &PageManager::onFailed);
    }
}

PageManager::~PageManager()
{
    cancelAllJobs();
    if (m_cache && m_documentId != 0)
        m_cache->setPinned(m_documentId, {});
}

int PageManager::bucketWidth(int width)
{
    if (width <= 64)
        return 64;
    if (width > kMaxEdge)
        width = kMaxEdge;
    return ((width + 63) / 64) * 64;
}

void PageManager::cancelAllJobs()
{
    if (m_renderer) {
        for (auto it = m_jobs.cbegin(); it != m_jobs.cend(); ++it)
            m_renderer->cancel(it.key());
    }
    m_jobs.clear();
    m_requestedWidths.clear();
}

void PageManager::forgetJob(quint64 jobId)
{
    const auto it = m_jobs.find(jobId);
    if (it == m_jobs.end())
        return;
    const Job job = it.value();
    m_jobs.erase(it);
    auto wit = m_requestedWidths.find(job.page);
    if (wit != m_requestedWidths.end()) {
        wit->remove(job.width);
        if (wit->isEmpty())
            m_requestedWidths.erase(wit);
    }
}

void PageManager::setDocument(PdfDocumentPtr document, quint64 documentId)
{
    cancelAllJobs();
    if (m_renderer && m_documentId != 0)
        m_renderer->cancelDocument(m_documentId);
    if (m_cache && m_documentId != 0) {
        m_cache->setPinned(m_documentId, {});
        m_cache->removeDocument(m_documentId);
    }
    m_failed.clear();
    m_document = std::move(document);
    m_documentId = m_document ? documentId : 0;
    emit sourceReset();
}

void PageManager::setViewRotation(int quarterTurns)
{
    const int rotation = ((quarterTurns % 4) + 4) % 4;
    if (rotation == m_rotation)
        return;
    // Jobs for the old orientation are useless now.
    cancelAllJobs();
    m_failed.clear();
    m_rotation = rotation;
    emit sourceReset();
}

int PageManager::pageCount() const
{
    return m_document ? m_document->pageCount() : 0;
}

QSizeF PageManager::pageSize(int page) const
{
    if (!m_document || page < 0 || page >= m_document->pageCount())
        return {};
    return m_document->page(page).displaySize(m_rotation);
}

QSize PageManager::renderSize(int page, int desiredWidth) const
{
    const QSizeF pts = pageSize(page);
    if (pts.width() <= 0 || pts.height() <= 0)
        return {};
    const qreal aspect = pts.height() / pts.width();
    int width = bucketWidth(desiredWidth > 0 ? desiredWidth : kDefaultWidth);
    // Keep the height and total pixel count bounded for extreme aspect ratios
    // (a 1 x 200 inch strip must not allocate gigabytes).
    auto heightFor = [aspect](int w) { return std::max(1, int(std::lround(w * aspect))); };
    while (width > 64 && (heightFor(width) > kMaxEdge || qint64(width) * heightFor(width) > kMaxPixels))
        width -= 64;
    return QSize(width, std::min(heightFor(width), kMaxEdge));
}

QImage PageManager::image(int page, QSize desiredPixelSize, ImageUrgency urgency)
{
    if (!m_document || page < 0 || page >= m_document->pageCount())
        return {};

    int desiredWidth = desiredPixelSize.width();
    if (desiredWidth <= 0 && desiredPixelSize.height() > 0) {
        const QSizeF pts = pageSize(page);
        if (pts.height() > 0)
            desiredWidth = int(std::lround(desiredPixelSize.height() * pts.width() / pts.height()));
    }
    const QSize size = renderSize(page, desiredWidth);
    if (size.isEmpty())
        return {};

    QImage best;
    if (m_cache) {
        best = m_cache->best(m_documentId, page, m_rotation, size.width());
        if (!best.isNull() && best.width() == size.width())
            return best;
    }
    if (!m_failed.contains(page))
        schedule(page, size, toPriority(urgency));
    return best;
}

void PageManager::schedule(int page, QSize pixelSize, RenderPriority priority)
{
    if (!m_renderer || !m_document || pixelSize.isEmpty())
        return;

    auto& widths = m_requestedWidths[page];
    if (widths.contains(pixelSize.width())) {
        // Already in flight; re-request only to raise its priority (the
        // renderer coalesces identical requests and keeps the job id).
        for (auto it = m_jobs.begin(); it != m_jobs.end(); ++it) {
            if (it->page == page && it->width == pixelSize.width()) {
                if (int(priority) < int(it->priority)) {
                    RenderRequest req;
                    req.document = m_document;
                    req.documentId = m_documentId;
                    req.page = page;
                    req.pixelSize = pixelSize;
                    req.viewRotation = m_rotation;
                    req.priority = priority;
                    const quint64 id = m_renderer->request(req);
                    if (id == it.key()) {
                        it->priority = priority;
                    } else {
                        // Not coalesced (job finished meanwhile): track the new one.
                        m_jobs.insert(id, Job{page, pixelSize.width(), priority});
                    }
                }
                return;
            }
        }
        return;
    }

    RenderRequest req;
    req.document = m_document;
    req.documentId = m_documentId;
    req.page = page;
    req.pixelSize = pixelSize;
    req.viewRotation = m_rotation;
    req.priority = priority;
    const quint64 id = m_renderer->request(req);
    if (id == 0)
        return;
    widths.insert(pixelSize.width());
    m_jobs.insert(id, Job{page, pixelSize.width(), priority});
}

void PageManager::setVisiblePages(const QList<int>& visible, const QList<int>& prefetch, QSize pixelSizeHint)
{
    if (!m_document) {
        cancelAllJobs();
        return;
    }
    const int count = m_document->pageCount();

    QSet<int> visibleSet;
    for (int p : visible) {
        if (p >= 0 && p < count)
            visibleSet.insert(p);
    }

    QList<int> prefetchPages;
    QSet<int> nearSet = visibleSet;
    for (int p : prefetch) {
        if (p < 0 || p >= count || nearSet.contains(p))
            continue;
        const int position = int(prefetchPages.size());
        if (!m_prefetchEnabled && position >= kAdjacentEntries)
            break;
        prefetchPages.append(p);
        nearSet.insert(p);
    }

    // Pin what is on screen plus the pages the next/previous turn needs.
    if (m_cache) {
        QSet<int> pinned = visibleSet;
        for (int i = 0; i < prefetchPages.size() && i < kAdjacentEntries; ++i)
            pinned.insert(prefetchPages.at(i));
        m_cache->setPinned(m_documentId, pinned);
    }

    // Cancel speculative jobs for pages that are no longer near.
    if (m_renderer) {
        QList<quint64> stale;
        for (auto it = m_jobs.cbegin(); it != m_jobs.cend(); ++it) {
            if (it->priority != RenderPriority::Visible && !nearSet.contains(it->page))
                stale.append(it.key());
        }
        for (quint64 id : stale) {
            m_renderer->cancel(id);
            forgetJob(id);
        }
    }

    if (pixelSizeHint.width() <= 0)
        return;

    auto ensure = [this](int page, int width, RenderPriority priority) {
        if (m_failed.contains(page))
            return;
        const QSize size = renderSize(page, width);
        if (size.isEmpty())
            return;
        if (m_cache && m_cache->contains(PageImageKey{m_documentId, page, m_rotation, size.width()}))
            return;
        schedule(page, size, priority);
    };

    for (int p : visible) {
        if (visibleSet.contains(p))
            ensure(p, pixelSizeHint.width(), RenderPriority::Visible);
    }
    for (int i = 0; i < prefetchPages.size(); ++i) {
        ensure(prefetchPages.at(i), pixelSizeHint.width(),
               i < kAdjacentEntries ? RenderPriority::Adjacent : RenderPriority::Prefetch);
    }
}

void PageManager::onRendered(quint64 jobId, quint64 documentId, int page, QSize size, int rotation,
                             const QImage& image)
{
    Q_UNUSED(size);
    if (!m_jobs.contains(jobId))
        return; // someone else's job, or one we cancelled
    forgetJob(jobId);
    if (documentId != m_documentId || rotation != m_rotation || image.isNull() || !m_document)
        return;
    if (page < 0 || page >= m_document->pageCount())
        return;
    if (m_cache)
        m_cache->insert(PageImageKey{documentId, page, rotation, image.width()}, image);
    m_failed.remove(page);
    emit imageUpdated(page);
}

void PageManager::onFailed(quint64 jobId, quint64 documentId, int page, const QString& message)
{
    if (!m_jobs.contains(jobId))
        return;
    forgetJob(jobId);
    if (documentId != m_documentId)
        return;
    qCWarning(lcReader) << "Page" << page + 1 << "could not be rendered:" << message;
    m_failed.insert(page);
}

} // namespace flipx
