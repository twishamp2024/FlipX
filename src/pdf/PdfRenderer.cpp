#include "pdf/PdfRenderer.h"

#include "core/Logger.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>
#include <QThreadPool>
#include <QWaitCondition>

#include <algorithm>
#include <exception>
#include <vector>

namespace flipx {

namespace {

struct Job {
    quint64 id = 0;
    quint64 sequence = 0; // FIFO order within a priority
    RenderRequest request;
    CancellationSource cancel;
    bool running = false;
};
using JobPtr = std::shared_ptr<Job>;

int normalizedRotation(int r)
{
    return ((r % 4) + 4) % 4;
}

bool sameTarget(const RenderRequest& a, const RenderRequest& b)
{
    return a.documentId == b.documentId && a.page == b.page && a.pixelSize == b.pixelSize
        && normalizedRotation(a.viewRotation) == normalizedRotation(b.viewRotation);
}

int defaultThreadCount()
{
    return std::clamp(QThread::idealThreadCount() - 1, 1, 4);
}

} // namespace

// Shared state of a PdfRenderer.
//
// Locking: `mutex` guards every field below it. It is never held while
// calling into a document (renderPage takes the global PDFium lock), so the
// only lock order is renderer mutex -> nothing, PDFium lock -> nothing.
// Worker tasks capture a raw Impl* because ~PdfRenderer waits for all of them.
struct PdfRenderer::Impl {
    PdfRenderer* owner = nullptr;

    mutable QMutex mutex;
    QWaitCondition stateChanged; // signalled when a job finishes or a worker exits

    std::vector<JobPtr> queue;                      // not started yet
    QHash<quint64, JobPtr> running;                 // inside renderPage
    QHash<quint64, RenderRequest> awaitingDelivery; // result posted, not yet emitted
    quint64 nextId = 1;
    quint64 nextSequence = 0;
    int maxThreads = defaultThreadCount();
    int activeWorkers = 0;
    bool shuttingDown = false;

    QThreadPool pool;

    // --- *Locked functions require `mutex` ---
    void spawnWorkersLocked();
    JobPtr takeNextLocked();
    JobPtr findActiveLocked(const RenderRequest& r) const;

    void workerLoop();
    void postResult(quint64 jobId, const RenderRequest& request, Result<QImage>&& result);
    // Runs on the owner thread: returns true (and forgets the job) if its
    // result should still be emitted.
    static bool claimDelivery(PdfRenderer* self, quint64 jobId);
};

void PdfRenderer::Impl::spawnWorkersLocked()
{
    // Workers inside renderPage() are busy; only the idle ones (between jobs)
    // will pick up queued work. Spawn until every queued job has a worker.
    while (!shuttingDown && activeWorkers < maxThreads && activeWorkers - int(running.size()) < int(queue.size())) {
        ++activeWorkers;
        pool.start([this] { workerLoop(); });
    }
}

JobPtr PdfRenderer::Impl::takeNextLocked()
{
    if (queue.empty())
        return {};
    auto best = std::min_element(queue.begin(), queue.end(), [](const JobPtr& a, const JobPtr& b) {
        const int pa = int(a->request.priority);
        const int pb = int(b->request.priority);
        return pa != pb ? pa < pb : a->sequence < b->sequence;
    });
    JobPtr job = *best;
    queue.erase(best);
    return job;
}

JobPtr PdfRenderer::Impl::findActiveLocked(const RenderRequest& r) const
{
    for (const JobPtr& j : queue) {
        if (!j->cancel.isCancelled() && sameTarget(j->request, r))
            return j;
    }
    for (const JobPtr& j : running) {
        if (!j->cancel.isCancelled() && sameTarget(j->request, r))
            return j;
    }
    return {};
}

void PdfRenderer::Impl::workerLoop()
{
    for (;;) {
        JobPtr job;
        {
            QMutexLocker locker(&mutex);
            // Surplus workers (after setMaxThreads() lowered the limit) retire.
            job = (shuttingDown || activeWorkers > maxThreads) ? JobPtr() : takeNextLocked();
            if (!job) {
                --activeWorkers;
                stateChanged.wakeAll();
                return;
            }
            job->running = true;
            running.insert(job->id, job);
        }

        Result<QImage> result = Error{ErrorCode::Unknown, QString()};
        const RenderRequest& req = job->request;
        RenderOptions options;
        options.pixelSize = req.pixelSize;
        options.viewRotation = req.viewRotation;
        try {
            result = req.document->renderPage(req.page, options, job->cancel.token());
        } catch (const std::exception& e) {
            result = Error{ErrorCode::RenderFailed,
                           QStringLiteral("Rendering failed: %1").arg(QString::fromLocal8Bit(e.what()))};
        } catch (...) {
            result = Error{ErrorCode::RenderFailed, QStringLiteral("Rendering failed")};
        }

        {
            QMutexLocker locker(&mutex);
            running.remove(job->id);
            const bool deliver = !shuttingDown && !job->cancel.isCancelled()
                                 && result.code() != ErrorCode::Cancelled;
            if (deliver) {
                awaitingDelivery.insert(job->id, job->request);
                postResult(job->id, job->request, std::move(result));
            }
            stateChanged.wakeAll();
        }
        // Drop our document reference outside the lock: it may be the last
        // one and closing a document takes the PDFium lock.
        job.reset();
    }
}

bool PdfRenderer::Impl::claimDelivery(PdfRenderer* self, quint64 jobId)
{
    RenderRequest released; // destroyed after unlocking (may close the document)
    QMutexLocker locker(&self->d->mutex);
    auto it = self->d->awaitingDelivery.find(jobId);
    if (it == self->d->awaitingDelivery.end())
        return false;
    released = std::move(it.value());
    self->d->awaitingDelivery.erase(it);
    locker.unlock();
    return true;
}

void PdfRenderer::Impl::postResult(quint64 jobId, const RenderRequest& request, Result<QImage>&& result)
{
    PdfRenderer* self = owner;
    const quint64 documentId = request.documentId;
    const int page = request.page;
    if (result.ok()) {
        const QSize size = request.pixelSize;
        const int rotation = request.viewRotation;
        QImage image = std::move(result).value();
        // Queued to the owner's thread. Qt drops the call if `self` is
        // destroyed first; claimDelivery() filters cancellations that happen
        // after the result was posted.
        QMetaObject::invokeMethod(
            self,
            [self, jobId, documentId, page, size, rotation, image = std::move(image)]() {
                if (claimDelivery(self, jobId))
                    emit self->pageRendered(jobId, documentId, page, size, rotation, image);
            },
            Qt::QueuedConnection);
    } else {
        const QString message = result.error().message.isEmpty() ? describe(result.code()) : result.error().message;
        qCDebug(lcRender) << "Render job" << jobId << "page" << page << "failed:" << message;
        QMetaObject::invokeMethod(
            self,
            [self, jobId, documentId, page, message]() {
                if (claimDelivery(self, jobId))
                    emit self->renderFailed(jobId, documentId, page, message);
            },
            Qt::QueuedConnection);
    }
}

// ---------------------------------------------------------------------------

PdfRenderer::PdfRenderer(QObject* parent) : QObject(parent), d(std::make_shared<Impl>())
{
    d->owner = this;
    d->pool.setMaxThreadCount(8); // concurrency is limited by maxThreads, not the pool
    d->pool.setExpiryTimeout(30000);
    d->pool.setObjectName(QStringLiteral("FlipX.PdfRenderer"));
}

PdfRenderer::~PdfRenderer()
{
    std::vector<JobPtr> dropped;
    QHash<quint64, RenderRequest> undelivered;
    {
        QMutexLocker locker(&d->mutex);
        d->shuttingDown = true;
        dropped.swap(d->queue);
        for (const JobPtr& j : std::as_const(d->running))
            j->cancel.cancel();
        undelivered.swap(d->awaitingDelivery);
        while (d->activeWorkers > 0)
            d->stateChanged.wait(&d->mutex);
    }
    d->pool.waitForDone();
    // Results already posted to this object are discarded by ~QObject.
}

void PdfRenderer::setMaxThreads(int threads)
{
    QMutexLocker locker(&d->mutex);
    d->maxThreads = std::clamp(threads, 1, 8);
    d->spawnWorkersLocked();
}

int PdfRenderer::maxThreads() const
{
    QMutexLocker locker(&d->mutex);
    return d->maxThreads;
}

quint64 PdfRenderer::request(const RenderRequest& request)
{
    QMutexLocker locker(&d->mutex);
    if (request.document && !d->shuttingDown) {
        if (JobPtr existing = d->findActiveLocked(request)) {
            if (!existing->running && int(request.priority) < int(existing->request.priority))
                existing->request.priority = request.priority;
            return existing->id;
        }
    }

    const quint64 id = d->nextId++;
    if (d->shuttingDown)
        return id;

    if (!request.document) {
        // Never returns 0 and never drops silently: report asynchronously.
        qCWarning(lcRender) << "Render request without a document (page" << request.page << ")";
        d->awaitingDelivery.insert(id, request);
        d->postResult(id, request, Error{ErrorCode::InvalidArgument, QStringLiteral("No document given")});
        return id;
    }

    auto job = std::make_shared<Job>();
    job->id = id;
    job->sequence = d->nextSequence++;
    job->request = request;
    d->queue.push_back(std::move(job));
    d->spawnWorkersLocked();
    return id;
}

void PdfRenderer::cancel(quint64 jobId)
{
    JobPtr dropped;
    RenderRequest undelivered;
    QMutexLocker locker(&d->mutex);
    auto it = std::find_if(d->queue.begin(), d->queue.end(), [jobId](const JobPtr& j) { return j->id == jobId; });
    if (it != d->queue.end()) {
        dropped = *it;
        d->queue.erase(it);
    }
    if (JobPtr j = d->running.value(jobId))
        j->cancel.cancel();
    undelivered = d->awaitingDelivery.take(jobId);
    d->stateChanged.wakeAll();
    locker.unlock();
}

void PdfRenderer::cancelDocument(quint64 documentId)
{
    cancelIf([documentId](const RenderRequest& r) { return r.documentId == documentId; });
}

void PdfRenderer::cancelIf(const std::function<bool(const RenderRequest&)>& predicate)
{
    if (!predicate)
        return;
    std::vector<JobPtr> dropped;          // released outside the lock
    std::vector<RenderRequest> undelivered;
    {
        QMutexLocker locker(&d->mutex);
        auto keepEnd = std::stable_partition(d->queue.begin(), d->queue.end(),
                                             [&](const JobPtr& j) { return !predicate(j->request); });
        dropped.assign(std::make_move_iterator(keepEnd), std::make_move_iterator(d->queue.end()));
        d->queue.erase(keepEnd, d->queue.end());
        for (const JobPtr& j : std::as_const(d->running)) {
            if (predicate(j->request))
                j->cancel.cancel();
        }
        for (auto it = d->awaitingDelivery.begin(); it != d->awaitingDelivery.end();) {
            if (predicate(it.value())) {
                undelivered.push_back(std::move(it.value()));
                it = d->awaitingDelivery.erase(it);
            } else {
                ++it;
            }
        }
        d->stateChanged.wakeAll();
    }
}

void PdfRenderer::cancelAll()
{
    cancelIf([](const RenderRequest&) { return true; });
}

int PdfRenderer::pendingCount() const
{
    QMutexLocker locker(&d->mutex);
    return int(d->queue.size()) + int(d->running.size());
}

bool PdfRenderer::waitForIdle(int timeoutMs)
{
    QDeadlineTimer deadline(timeoutMs < 0 ? QDeadlineTimer(QDeadlineTimer::Forever) : QDeadlineTimer(timeoutMs));
    QMutexLocker locker(&d->mutex);
    while (!d->queue.empty() || !d->running.isEmpty()) {
        if (!d->stateChanged.wait(&d->mutex, deadline))
            return d->queue.empty() && d->running.isEmpty();
    }
    return true;
}

} // namespace flipx
