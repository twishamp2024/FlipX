#include "pdf/PdfSearchEngine.h"

#include "core/Logger.h"

#include <QMetaObject>
#include <QThreadPool>

#include <exception>

namespace flipx {

// Owner-thread state lives directly in Impl (start/cancel/delivery all run on
// the owner's thread). Worker tasks only touch their own copies of the
// inputs plus `runningWorkers`; they post results back with queued
// invocations whose context is the engine, so nothing is delivered after it
// has been destroyed. The destructor cancels and waits for the worker.
struct PdfSearchEngine::Impl {
    PdfSearchEngine* owner = nullptr;
    QThreadPool pool; // one thread: searches run strictly one after another

    quint64 nextId = 1;
    quint64 activeId = 0;      // most recently started search
    bool activeRunning = false; // activeId has neither finished nor been cancelled
    CancellationSource activeCancel;

    static void runSearch(PdfSearchEngine* self, PdfDocumentPtr document, QString query, SearchFlags flags,
                          int startPage, int viewRotation, quint64 searchId, CancellationToken token);
};

void PdfSearchEngine::Impl::runSearch(PdfSearchEngine* self, PdfDocumentPtr document, QString query,
                                      SearchFlags flags, int startPage, int viewRotation, quint64 searchId,
                                      CancellationToken token)
{
    int total = 0;
    bool cancelled = false;
    const int pageCount = document ? document->pageCount() : 0;
    if (pageCount > 0 && !query.trimmed().isEmpty()) {
        const int first = ((startPage % pageCount) + pageCount) % pageCount;
        for (int i = 0; i < pageCount; ++i) {
            if (token.isCancelled()) {
                cancelled = true;
                break;
            }
            const int page = (first + i) % pageCount;
            QList<PdfSearchHit> hits;
            try {
                hits = document->findInPage(page, query, flags, viewRotation);
            } catch (const std::exception& e) {
                qCWarning(lcPdf) << "Search failed on page" << page << ":" << e.what();
            }
            if (token.isCancelled()) {
                cancelled = true;
                break;
            }
            if (!hits.isEmpty()) {
                total += int(hits.size());
                QMetaObject::invokeMethod(
                    self,
                    [self, searchId, hits = std::move(hits)]() {
                        if (self->d->activeId == searchId && self->d->activeRunning)
                            emit self->hitsFound(searchId, hits);
                    },
                    Qt::QueuedConnection);
            }
            const int searched = i + 1;
            QMetaObject::invokeMethod(
                self,
                [self, searchId, searched, pageCount]() {
                    if (self->d->activeId == searchId && self->d->activeRunning)
                        emit self->progress(searchId, searched, pageCount);
                },
                Qt::QueuedConnection);
        }
    } else if (token.isCancelled()) {
        cancelled = true;
    }

    // Release the document on this thread before announcing completion.
    document.reset();
    QMetaObject::invokeMethod(
        self,
        [self, searchId, total, cancelled]() {
            if (self->d->activeId == searchId)
                self->d->activeRunning = false;
            emit self->finished(searchId, total, cancelled);
        },
        Qt::QueuedConnection);
}

PdfSearchEngine::PdfSearchEngine(QObject* parent) : QObject(parent), d(std::make_shared<Impl>())
{
    d->owner = this;
    d->pool.setMaxThreadCount(1);
    d->pool.setObjectName(QStringLiteral("FlipX.PdfSearch"));
}

PdfSearchEngine::~PdfSearchEngine()
{
    d->activeCancel.cancel();
    d->pool.waitForDone();
    // Posted-but-undelivered results are discarded by ~QObject.
}

void PdfSearchEngine::start(PdfDocumentPtr document, const QString& query, SearchFlags flags, int startPage,
                            int viewRotation)
{
    // Cancel the previous search; it still reports finished(..., true).
    d->activeCancel.cancel();

    const quint64 id = d->nextId++;
    d->activeId = id;
    d->activeRunning = true;
    d->activeCancel = CancellationSource();
    emit started(id, query);

    if (!document || query.trimmed().isEmpty() || document->pageCount() <= 0) {
        // Nothing to search: finish asynchronously, like a real search.
        QMetaObject::invokeMethod(
            this,
            [this, id]() {
                if (d->activeId == id)
                    d->activeRunning = false;
                emit finished(id, 0, false);
            },
            Qt::QueuedConnection);
        return;
    }

    PdfSearchEngine* self = this;
    const CancellationToken token = d->activeCancel.token();
    d->pool.start([self, document = std::move(document), query, flags, startPage, viewRotation, id, token]() mutable {
        Impl::runSearch(self, std::move(document), query, flags, startPage, viewRotation, id, token);
    });
}

void PdfSearchEngine::cancel()
{
    d->activeCancel.cancel();
    d->activeRunning = false;
}

bool PdfSearchEngine::isRunning() const
{
    return d->activeRunning;
}

quint64 PdfSearchEngine::currentSearchId() const
{
    return d->activeId;
}

QList<PdfSearchHit> PdfSearchEngine::searchAll(IPdfDocument& document, const QString& query, SearchFlags flags,
                                               int viewRotation)
{
    QList<PdfSearchHit> all;
    if (query.trimmed().isEmpty())
        return all;
    const int pages = document.pageCount();
    for (int page = 0; page < pages; ++page)
        all.append(document.findInPage(page, query, flags, viewRotation));
    return all;
}

} // namespace flipx
