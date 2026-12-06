#include "PdfImageProvider.h"

#include "core/Logger.h"

#include <QMutexLocker>
#include <QPointer>
#include <QQuickTextureFactory>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace flipx {

// ------------------------------------------------------------ DocumentRegistry

quint64 DocumentRegistry::add(PdfDocumentPtr document)
{
    if (!document)
        return 0;
    QMutexLocker lock(&m_mutex);
    const quint64 id = m_next++;
    m_docs.insert(id, std::move(document));
    return id;
}

void DocumentRegistry::remove(quint64 id)
{
    PdfDocumentPtr doomed; // released outside the lock
    {
        QMutexLocker lock(&m_mutex);
        doomed = m_docs.take(id);
    }
}

PdfDocumentPtr DocumentRegistry::find(quint64 id) const
{
    QMutexLocker lock(&m_mutex);
    return m_docs.value(id);
}

// ------------------------------------------------------------ image response

namespace {

constexpr int kMinWidth = 16;
constexpr int kMaxWidth = 4096;
constexpr int kThumbnailMaxWidth = 320;
constexpr int kMaxHeight = 8192;
constexpr qint64 kMaxPixels = 32ll * 1000 * 1000;

class PdfImageResponse;

// State shared between the response (QML loader thread) and the render
// watcher (GUI thread). `owner` is cleared by the response's destructor under
// the mutex, so a delivery never touches a destroyed response.
struct ResponseState {
    QMutex mutex;
    PdfImageResponse* owner = nullptr;
    bool done = false;
    bool cancelled = false;
    QImage image;
    QString error;
};

class PdfImageResponse final : public QQuickImageResponse {
public:
    PdfImageResponse() : m_state(std::make_shared<ResponseState>()) { m_state->owner = this; }

    ~PdfImageResponse() override
    {
        QMutexLocker lock(&m_state->mutex);
        m_state->owner = nullptr;
    }

    std::shared_ptr<ResponseState> state() const { return m_state; }

    QQuickTextureFactory* textureFactory() const override
    {
        QMutexLocker lock(&m_state->mutex);
        if (m_state->image.isNull())
            return nullptr;
        return QQuickTextureFactory::textureFactoryForImage(m_state->image);
    }

    QString errorString() const override
    {
        QMutexLocker lock(&m_state->mutex);
        return m_state->error;
    }

    void cancel() override
    {
        {
            QMutexLocker lock(&m_state->mutex);
            m_state->cancelled = true;
        }
        if (m_onCancel)
            m_onCancel();
        deliver(m_state, {}, QStringLiteral("Cancelled"));
    }

    void setCancelHandler(std::function<void()> handler) { m_onCancel = std::move(handler); }

    // Thread-safe, idempotent: stores the outcome and queues finished() on
    // the response's own thread.
    static void deliver(const std::shared_ptr<ResponseState>& state, const QImage& image, const QString& error)
    {
        QMutexLocker lock(&state->mutex);
        if (state->done)
            return;
        state->done = true;
        state->image = image;
        state->error = image.isNull() && error.isEmpty() ? QStringLiteral("Rendering failed") : error;
        if (PdfImageResponse* owner = state->owner) {
            // Posting while holding the mutex keeps `owner` alive for the call;
            // Qt discards the event if the response is deleted before it runs.
            QMetaObject::invokeMethod(owner, [owner] { emit owner->finished(); }, Qt::QueuedConnection);
        }
    }

private:
    std::shared_ptr<ResponseState> m_state;
    std::function<void()> m_onCancel;
};

// PdfRenderer coalesces identical requests (same document, page, size and
// rotation) into one job, so several responses can wait on the same job id.
// Watchers count their interest per (renderer, job) so that cancelling one
// response never cancels a render another response still needs.
// GUI thread only (watchers live on the renderer's thread).
using JobRefKey = std::pair<quintptr, quint64>;

QHash<JobRefKey, int>& jobRefs()
{
    static QHash<JobRefKey, int> refs;
    return refs;
}

// Lives on the GUI thread (the renderer's thread) while a render is pending.
class RenderWatcher final : public QObject {
public:
    RenderWatcher(std::shared_ptr<ResponseState> state, PdfRenderer* renderer, PageTextureCache* cache,
                  PageImageKey key)
        : QObject(renderer), m_state(std::move(state)), m_renderer(renderer),
          m_rendererKey(reinterpret_cast<quintptr>(renderer)), m_cache(cache), m_key(key)
    {
        m_renderedConn = connect(renderer, &PdfRenderer::pageRendered, this,
                [this](quint64 jobId, quint64, int, QSize, int, const QImage& image) {
                    if (jobId != m_jobId)
                        return;
                    release();
                    if (!image.isNull() && m_cache)
                        m_cache->insert(m_key, image);
                    PdfImageResponse::deliver(m_state, image, image.isNull() ? QStringLiteral("Empty image") : QString());
                    finish();
                });
        m_failedConn = connect(renderer, &PdfRenderer::renderFailed, this,
                [this](quint64 jobId, quint64, int, const QString& message) {
                    if (jobId != m_jobId)
                        return;
                    release();
                    PdfImageResponse::deliver(m_state, {}, message);
                    finish();
                });
    }

    ~RenderWatcher() override
    {
        release();
        // Renderer shutting down (we are its child) or cancelled: make sure
        // the response still finishes.
        PdfImageResponse::deliver(m_state, {}, QStringLiteral("Cancelled"));
    }

    void setJobId(quint64 id)
    {
        release();
        m_jobId = id;
        if (m_jobId != 0) {
            ++jobRefs()[JobRefKey{m_rendererKey, m_jobId}];
            m_holdsRef = true;
        }
    }

    void cancelJob()
    {
        // Only cancel the render when no other response shares the job.
        const int remaining = release();
        if (m_renderer && m_jobId != 0 && remaining == 0)
            m_renderer->cancel(m_jobId);
        finish();
    }

private:
    // Drops this watcher's interest in the job; returns how many other
    // watchers still wait on it.
    int release()
    {
        if (!m_holdsRef)
            return 0;
        m_holdsRef = false;
        auto& refs = jobRefs();
        const auto it = refs.find(JobRefKey{m_rendererKey, m_jobId});
        if (it == refs.end())
            return 0;
        if (--it.value() > 0)
            return it.value();
        refs.erase(it);
        return 0;
    }

    void finish()
    {
        QObject::disconnect(m_renderedConn);
        QObject::disconnect(m_failedConn);
        deleteLater();
    }

    QMetaObject::Connection m_renderedConn;
    QMetaObject::Connection m_failedConn;
    std::shared_ptr<ResponseState> m_state;
    QPointer<PdfRenderer> m_renderer;
    quintptr m_rendererKey = 0;
    PageTextureCache* m_cache;
    PageImageKey m_key;
    quint64 m_jobId = 0;
    bool m_holdsRef = false;
};

} // namespace

PdfImageProvider::PdfImageProvider(DocumentRegistry* registry, PdfRenderer* renderer, PageTextureCache* cache)
    : m_registry(registry), m_renderer(renderer), m_cache(cache)
{
}

PdfImageProvider::~PdfImageProvider() = default;

bool PdfImageProvider::parseId(const QString& id, quint64* docId, int* page, int* width, int* rotation)
{
    QString clean = id;
    const qsizetype query = clean.indexOf(QLatin1Char('?'));
    if (query >= 0)
        clean.truncate(query);
    const QStringList parts = clean.split(QLatin1Char('/'));
    if (parts.size() != 3 && parts.size() != 4)
        return false;

    bool ok = false;
    const quint64 d = parts.at(0).toULongLong(&ok);
    if (!ok || d == 0)
        return false;
    const int p = parts.at(1).toInt(&ok);
    if (!ok || p < 0)
        return false;
    const int w = parts.at(2).toInt(&ok);
    if (!ok || w <= 0)
        return false;
    int r = 0;
    if (parts.size() == 4) {
        r = parts.at(3).toInt(&ok);
        if (!ok || r < 0 || r > 3)
            return false;
    }
    if (docId)
        *docId = d;
    if (page)
        *page = p;
    if (width)
        *width = w;
    if (rotation)
        *rotation = r;
    return true;
}

QQuickImageResponse* PdfImageProvider::requestImageResponse(const QString& id, const QSize& requestedSize)
{
    auto* response = new PdfImageResponse;
    const auto state = response->state();

    quint64 docId = 0;
    int page = -1;
    int width = 0;
    int rotation = 0;
    if (!parseId(id, &docId, &page, &width, &rotation)) {
        PdfImageResponse::deliver(state, {}, QStringLiteral("Malformed image id: %1").arg(id));
        return response;
    }
    PdfDocumentPtr doc = m_registry ? m_registry->find(docId) : PdfDocumentPtr{};
    if (!doc) {
        PdfImageResponse::deliver(state, {}, QStringLiteral("Unknown document %1").arg(docId));
        return response;
    }
    if (page >= doc->pageCount()) {
        PdfImageResponse::deliver(state, {}, QStringLiteral("Page %1 does not exist").arg(page + 1));
        return response;
    }
    QPointer<PdfRenderer> renderer = m_renderer;
    if (!renderer) {
        PdfImageResponse::deliver(state, {}, QStringLiteral("Renderer unavailable"));
        return response;
    }

    // Geometry: requestedSize (sourceSize in QML) wins over the id's width.
    const QSizeF pts = doc->page(page).displaySize(rotation);
    if (pts.width() <= 0 || pts.height() <= 0) {
        PdfImageResponse::deliver(state, {}, QStringLiteral("Page %1 has no size").arg(page + 1));
        return response;
    }
    const qreal aspect = pts.height() / pts.width();
    if (requestedSize.width() > 0)
        width = requestedSize.width();
    else if (requestedSize.height() > 0)
        width = int(std::lround(requestedSize.height() / aspect));
    width = std::clamp(width, kMinWidth, kMaxWidth);
    // Bound the height and pixel count for extreme aspect ratios (a hostile
    // 1 x 200 inch page must not allocate gigabytes).
    auto heightFor = [aspect](int w) { return std::max(1, int(std::lround(w * aspect))); };
    while (width > kMinWidth
           && (heightFor(width) > kMaxHeight || qint64(width) * heightFor(width) > kMaxPixels))
        width = std::max(kMinWidth, width * 3 / 4);
    const QSize pixelSize(width, std::min(heightFor(width), kMaxHeight));

    RenderRequest request;
    request.document = std::move(doc);
    request.documentId = docId;
    request.page = page;
    request.pixelSize = pixelSize;
    request.viewRotation = rotation;
    request.priority = width <= kThumbnailMaxWidth ? RenderPriority::Thumbnail : RenderPriority::Visible;

    PageTextureCache* cache = m_cache;
    const PageImageKey key{docId, page, rotation, width};

    // Shared between the GUI-side job and cancel(); only touched on the GUI thread.
    auto watcherSlot = std::make_shared<QPointer<RenderWatcher>>();

    response->setCancelHandler([renderer, watcherSlot] {
        if (!renderer)
            return;
        QMetaObject::invokeMethod(
            renderer.data(),
            [watcherSlot] {
                if (RenderWatcher* w = watcherSlot->data())
                    w->cancelJob();
            },
            Qt::QueuedConnection);
    });

    QMetaObject::invokeMethod(
        renderer.data(),
        [renderer, cache, key, request, state, watcherSlot] {
            if (!renderer) {
                PdfImageResponse::deliver(state, {}, QStringLiteral("Renderer unavailable"));
                return;
            }
            {
                QMutexLocker lock(&state->mutex);
                if (state->cancelled || state->done)
                    return;
            }
            if (cache) {
                const QImage cached = cache->find(key);
                if (!cached.isNull()) {
                    PdfImageResponse::deliver(state, cached, {});
                    return;
                }
            }
            auto* watcher = new RenderWatcher(state, renderer.data(), cache, key);
            *watcherSlot = watcher;
            const quint64 jobId = renderer->request(request);
            if (jobId == 0) {
                PdfImageResponse::deliver(state, {}, QStringLiteral("The renderer rejected the request"));
                delete watcher;
                return;
            }
            watcher->setJobId(jobId);
        },
        Qt::QueuedConnection);

    return response;
}

} // namespace flipx
