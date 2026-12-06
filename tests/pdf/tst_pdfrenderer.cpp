// PdfRenderer: asynchronous delivery, priorities, coalescing, cancellation,
// destruction safety.

#include "PdfFixtureBuilder.h"
#include "TestHelpers.h"

#include "pdf/PdfRenderer.h"

#include <QElapsedTimer>
#include <QMutex>
#include <QMutexLocker>
#include <QSemaphore>
#include <QSet>
#include <QSignalSpy>
#include <QTest>
#include <QThread>

#include <atomic>
#include <memory>

using namespace flipx;

namespace {

// IPdfDocument whose renderPage can be held at a gate, so tests control
// exactly when workers make progress. Records the order pages were rendered.
class GatedDocument final : public IPdfDocument {
public:
    explicit GatedDocument(int pageCount = 16)
    {
        for (int i = 0; i < pageCount; ++i) {
            PdfPage p;
            p.index = i;
            p.sizePoints = QSizeF(612, 792);
            m_pages.push_back(p);
        }
    }

    void setGated(bool gated) { m_gated = gated; }
    // Lets `n` gated renders through.
    void open(int n = 1000) { m_gate.release(n); }
    // Waits until `n` renders have entered renderPage.
    bool waitEntered(int n = 1, int timeoutMs = 5000) { return m_entered.tryAcquire(n, timeoutMs); }

    QList<int> renderedPages() const
    {
        QMutexLocker l(&m_mutex);
        return m_rendered;
    }
    int cancelledInside() const { return m_cancelledInside.load(); }
    int maxConcurrent() const { return m_maxConcurrent.load(); }

    QString filePath() const override { return QStringLiteral("gated.pdf"); }
    int pageCount() const override { return int(m_pages.size()); }
    PdfPage page(int index) const override { return m_pages.at(size_t(index)); }
    const std::vector<PdfPage>& pages() const override { return m_pages; }
    PdfMetadata metadata() const override { return {}; }

    Result<QImage> renderPage(int index, const RenderOptions& options, const CancellationToken& token) override
    {
        const int now = ++m_concurrent;
        int prev = m_maxConcurrent.load();
        while (now > prev && !m_maxConcurrent.compare_exchange_weak(prev, now)) {
        }
        m_entered.release();
        if (m_gated) {
            while (!m_gate.tryAcquire(1, 5)) {
                if (token.isCancelled()) {
                    ++m_cancelledInside;
                    --m_concurrent;
                    return Error{ErrorCode::Cancelled, QStringLiteral("cancelled")};
                }
            }
        }
        --m_concurrent;
        if (index < 0 || index >= pageCount())
            return Error{ErrorCode::OutOfRange, QStringLiteral("bad page")};
        {
            QMutexLocker l(&m_mutex);
            m_rendered.append(index);
        }
        QImage img(options.pixelSize, QImage::Format_ARGB32_Premultiplied);
        img.fill(QColor::fromHsv((index * 37) % 360, 200, 200));
        return img;
    }

    std::vector<PdfOutlineItem> outline() override { return {}; }
    QList<PdfLink> links(int, int) override { return {}; }
    int charCount(int) override { return 0; }
    QString pageText(int) override { return {}; }
    QString text(int, int, int) override { return {}; }
    int charIndexAt(int, QPointF, int, qreal) override { return -1; }
    QList<QRectF> textRects(int, int, int, int) override { return {}; }
    QList<PdfSearchHit> findInPage(int, const QString&, SearchFlags, int) override { return {}; }

private:
    std::vector<PdfPage> m_pages;
    std::atomic<bool> m_gated{false};
    QSemaphore m_gate;
    QSemaphore m_entered;
    mutable QMutex m_mutex;
    QList<int> m_rendered;
    std::atomic<int> m_cancelledInside{0};
    std::atomic<int> m_concurrent{0};
    std::atomic<int> m_maxConcurrent{0};
};

RenderRequest makeRequest(const PdfDocumentPtr& doc, int page, RenderPriority prio = RenderPriority::Visible,
                          quint64 documentId = 1, QSize size = QSize(60, 80), int rotation = 0)
{
    RenderRequest r;
    r.document = doc;
    r.documentId = documentId;
    r.page = page;
    r.pixelSize = size;
    r.viewRotation = rotation;
    r.priority = prio;
    return r;
}

// Collects delivered job ids (in delivery order) and the delivering thread.
struct Collector {
    QList<quint64> rendered;
    QList<int> renderedPages;
    QList<quint64> failed;
    QStringList failMessages;
    bool wrongThread = false; // also set for a size mismatch: any contract violation

    void attach(PdfRenderer& r)
    {
        QObject::connect(&r, &PdfRenderer::pageRendered, &r,
                         [this](quint64 id, quint64, int page, QSize size, int, const QImage& img) {
                             if (QThread::currentThread() != qApp->thread())
                                 wrongThread = true;
                             if (img.size() != size)
                                 wrongThread = true; // reported as a failure below
                             rendered.append(id);
                             renderedPages.append(page);
                         });
        QObject::connect(&r, &PdfRenderer::renderFailed, &r,
                         [this](quint64 id, quint64, int, const QString& message) {
                             if (QThread::currentThread() != qApp->thread())
                                 wrongThread = true;
                             failed.append(id);
                             failMessages.append(message);
                         });
    }
};

// Waits for the renderer to go idle and then drains the posted results.
void settle(PdfRenderer& r)
{
    QVERIFY(r.waitForIdle(10000));
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
}

} // namespace

class TestPdfRenderer : public QObject {
    Q_OBJECT

private:
    QString m_samplePath;

private slots:
    void initTestCase()
    {
        qRegisterMetaType<QImage>();
        m_samplePath = test::tempFile(QStringLiteral("renderer/sample.pdf"));
        QVERIFY(PdfFixtureBuilder::sampleBook(6).writeTo(m_samplePath));
    }

    void deliversRealPagesOnOwnerThread()
    {
        auto opened = PdfDocumentFactory::open(m_samplePath);
        QVERIFY(opened.ok());
        PdfDocumentPtr doc = opened.value();

        PdfRenderer renderer;
        renderer.setMaxThreads(3);
        QSignalSpy spy(&renderer, &PdfRenderer::pageRendered);
        Collector c;
        c.attach(renderer);

        QList<quint64> ids;
        for (int page = 0; page < 6; ++page)
            ids.append(renderer.request(makeRequest(doc, page, RenderPriority::Visible, 42, QSize(153, 198), page % 4)));
        for (const quint64 id : std::as_const(ids))
            QVERIFY(id != 0);
        QCOMPARE(QSet<quint64>(ids.begin(), ids.end()).size(), 6);

        QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 6, 10000);
        QVERIFY(!c.wrongThread);
        QVERIFY(c.failed.isEmpty());
        for (const QList<QVariant>& args : std::as_const(spy)) {
            const quint64 id = args.at(0).toULongLong();
            QVERIFY(ids.contains(id));
            QCOMPARE(args.at(1).toULongLong(), quint64(42));
            const int page = args.at(2).toInt();
            QCOMPARE(args.at(3).toSize(), QSize(153, 198));
            QCOMPARE(args.at(4).toInt(), page % 4);
            const QImage img = args.at(5).value<QImage>();
            QCOMPARE(img.size(), QSize(153, 198));
            QCOMPARE(img.format(), QImage::Format_ARGB32_Premultiplied);
        }
        QCOMPARE(renderer.pendingCount(), 0);
    }

    void priorityOrderWithOneThread()
    {
        auto fake = std::make_shared<GatedDocument>();
        fake->setGated(true);
        PdfRenderer renderer;
        renderer.setMaxThreads(1);
        Collector c;
        c.attach(renderer);

        // The first job occupies the only worker...
        renderer.request(makeRequest(fake, 0, RenderPriority::Thumbnail));
        QVERIFY(fake->waitEntered(1));
        // ...while the rest queue up.
        renderer.request(makeRequest(fake, 1, RenderPriority::Prefetch));
        renderer.request(makeRequest(fake, 2, RenderPriority::Thumbnail));
        renderer.request(makeRequest(fake, 3, RenderPriority::Visible));
        renderer.request(makeRequest(fake, 4, RenderPriority::Adjacent));
        renderer.request(makeRequest(fake, 5, RenderPriority::Visible));
        renderer.request(makeRequest(fake, 6, RenderPriority::Prefetch));
        QCOMPARE(renderer.pendingCount(), 7);

        fake->open();
        settle(renderer);
        const QList<int> expected{0, 3, 5, 4, 1, 6, 2};
        QCOMPARE(fake->renderedPages(), expected);
        QCOMPARE(c.renderedPages, expected); // delivered in the same order
        QVERIFY(!c.wrongThread);
    }

    void coalescesIdenticalRequests()
    {
        auto fake = std::make_shared<GatedDocument>();
        fake->setGated(true);
        PdfRenderer renderer;
        renderer.setMaxThreads(1);
        Collector c;
        c.attach(renderer);

        const quint64 running = renderer.request(makeRequest(fake, 0));
        QVERIFY(fake->waitEntered(1));
        // Identical to the running job.
        QCOMPARE(renderer.request(makeRequest(fake, 0)), running);
        // Rotation is compared modulo 4.
        const quint64 rotated = renderer.request(makeRequest(fake, 1, RenderPriority::Thumbnail, 1, QSize(60, 80), 1));
        QCOMPARE(renderer.request(makeRequest(fake, 1, RenderPriority::Thumbnail, 1, QSize(60, 80), 5)), rotated);
        // Different size, rotation, page or document identity => new jobs.
        const quint64 bigger = renderer.request(makeRequest(fake, 0, RenderPriority::Prefetch, 1, QSize(120, 160)));
        QVERIFY(bigger != running);
        const quint64 otherDoc = renderer.request(makeRequest(fake, 0, RenderPriority::Prefetch, 2));
        QVERIFY(otherDoc != running && otherDoc != bigger);
        QVERIFY(renderer.request(makeRequest(fake, 1, RenderPriority::Thumbnail, 1, QSize(60, 80), 2)) != rotated);

        // A more urgent duplicate raises the queued job's priority: page 1
        // (rotation 1) was Thumbnail, now Visible, so it runs before the
        // Prefetch jobs queued earlier.
        QCOMPARE(renderer.request(makeRequest(fake, 1, RenderPriority::Visible, 1, QSize(60, 80), 1)), rotated);
        QCOMPARE(renderer.pendingCount(), 5);

        fake->open();
        settle(renderer);
        QCOMPARE(c.rendered.size(), 5);
        QCOMPARE(QSet<quint64>(c.rendered.begin(), c.rendered.end()).size(), 5); // one result per job
        QCOMPARE(c.rendered.at(0), running);
        QCOMPARE(c.rendered.at(1), rotated);
        QCOMPARE(c.rendered.at(2), bigger);
        QCOMPARE(c.rendered.at(3), otherDoc);
    }

    void cancelSingleAndDocument()
    {
        auto fake = std::make_shared<GatedDocument>();
        fake->setGated(true);
        PdfRenderer renderer;
        renderer.setMaxThreads(1);
        Collector c;
        c.attach(renderer);

        const quint64 running = renderer.request(makeRequest(fake, 0, RenderPriority::Visible, 7));
        QVERIFY(fake->waitEntered(1));
        const quint64 j1 = renderer.request(makeRequest(fake, 1, RenderPriority::Visible, 7));
        const quint64 j2 = renderer.request(makeRequest(fake, 2, RenderPriority::Visible, 8));
        const quint64 j3 = renderer.request(makeRequest(fake, 3, RenderPriority::Visible, 7));
        const quint64 j4 = renderer.request(makeRequest(fake, 4, RenderPriority::Visible, 9));
        Q_UNUSED(j3);

        renderer.cancel(j1);
        QCOMPARE(renderer.pendingCount(), 4);
        renderer.cancelDocument(7); // drops j3 and cancels the running job
        QCOMPARE(renderer.pendingCount(), 3); // running + j2 + j4
        renderer.cancel(999999);   // unknown ids are ignored

        // The running job observes its cancelled token inside renderPage.
        QTRY_COMPARE_WITH_TIMEOUT(fake->cancelledInside(), 1, 5000);
        fake->open();
        settle(renderer);

        QCOMPARE(c.rendered, (QList<quint64>{j2, j4}));
        QVERIFY(c.failed.isEmpty());
        QCOMPARE(fake->renderedPages(), (QList<int>{2, 4}));
        Q_UNUSED(running);

        // A cancelled job id is not coalesced with: requesting it again
        // creates a fresh job that is delivered.
        fake->setGated(false);
        const quint64 again = renderer.request(makeRequest(fake, 1, RenderPriority::Visible, 7));
        QVERIFY(again != j1);
        settle(renderer);
        QVERIFY(c.rendered.contains(again));
    }

    void cancelIfAndCancelAll()
    {
        auto fake = std::make_shared<GatedDocument>();
        fake->setGated(true);
        PdfRenderer renderer;
        renderer.setMaxThreads(1);
        Collector c;
        c.attach(renderer);

        renderer.request(makeRequest(fake, 0));
        QVERIFY(fake->waitEntered(1));
        for (int p = 1; p <= 6; ++p)
            renderer.request(makeRequest(fake, p, p % 2 ? RenderPriority::Prefetch : RenderPriority::Thumbnail));
        renderer.cancelIf([](const RenderRequest& r) { return r.priority == RenderPriority::Thumbnail; });
        QCOMPARE(renderer.pendingCount(), 4); // running + pages 1, 3, 5

        renderer.cancelAll();
        QTRY_COMPARE_WITH_TIMEOUT(renderer.pendingCount(), 0, 5000);
        fake->open();
        settle(renderer);
        QVERIFY(c.rendered.isEmpty());
        QVERIFY(c.failed.isEmpty());
        QVERIFY(fake->renderedPages().isEmpty());
        renderer.cancelIf({}); // empty predicate is a no-op
    }

    void cancelAfterResultPostedSuppressesDelivery()
    {
        auto fake = std::make_shared<GatedDocument>();
        PdfRenderer renderer;
        Collector c;
        c.attach(renderer);
        const quint64 id = renderer.request(makeRequest(fake, 3));
        QVERIFY(renderer.waitForIdle(5000)); // finished and posted, not yet delivered
        renderer.cancel(id);
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        QVERIFY(c.rendered.isEmpty());
        QCOMPARE(fake->renderedPages(), QList<int>{3});
    }

    void parallelWorkers()
    {
        auto fake = std::make_shared<GatedDocument>();
        fake->setGated(true);
        PdfRenderer renderer;
        renderer.setMaxThreads(4);
        QCOMPARE(renderer.maxThreads(), 4);
        Collector c;
        c.attach(renderer);
        for (int p = 0; p < 8; ++p)
            renderer.request(makeRequest(fake, p));
        QVERIFY(fake->waitEntered(4)); // four jobs inside renderPage at once
        QCOMPARE(fake->maxConcurrent(), 4);
        fake->open();
        settle(renderer);
        QCOMPARE(c.rendered.size(), 8);
        QVERIFY(fake->maxConcurrent() <= 4);
    }

    // A job queued while another one is busy must start on a new worker
    // right away (busy workers are not available for the queue).
    void lateRequestRunsBesideBusyWorker()
    {
        auto fake = std::make_shared<GatedDocument>();
        fake->setGated(true);
        PdfRenderer renderer;
        renderer.setMaxThreads(3);
        Collector c;
        c.attach(renderer);

        renderer.request(makeRequest(fake, 0));
        QVERIFY(fake->waitEntered(1));
        renderer.request(makeRequest(fake, 1));
        QVERIFY(fake->waitEntered(1)); // second job inside renderPage while the first is held
        renderer.request(makeRequest(fake, 2));
        QVERIFY(fake->waitEntered(1));
        QCOMPARE(fake->maxConcurrent(), 3);

        // The limit still holds: a fourth job waits for a free worker.
        renderer.request(makeRequest(fake, 3));
        QVERIFY(!fake->waitEntered(1, 200));
        fake->open();
        settle(renderer);
        QCOMPARE(c.rendered.size(), 4);
        QVERIFY(fake->maxConcurrent() <= 3);
    }

    void maxThreadsIsClamped()
    {
        PdfRenderer renderer;
        QVERIFY(renderer.maxThreads() >= 1 && renderer.maxThreads() <= 8);
        renderer.setMaxThreads(0);
        QCOMPARE(renderer.maxThreads(), 1);
        renderer.setMaxThreads(100);
        QCOMPARE(renderer.maxThreads(), 8);
    }

    void renderFailedForBadPageAndMissingDocument()
    {
        auto opened = PdfDocumentFactory::open(m_samplePath);
        QVERIFY(opened.ok());
        PdfRenderer renderer;
        Collector c;
        c.attach(renderer);
        QSignalSpy failedSpy(&renderer, &PdfRenderer::renderFailed);

        const quint64 bad = renderer.request(makeRequest(opened.value(), 99, RenderPriority::Visible, 5));
        const quint64 tooBig = renderer.request(makeRequest(opened.value(), 0, RenderPriority::Visible, 5, QSize(40000, 10)));
        RenderRequest noDoc = makeRequest(nullptr, 0);
        const quint64 missing = renderer.request(noDoc);
        QVERIFY(bad != 0 && tooBig != 0 && missing != 0);

        QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 3, 10000);
        QVERIFY(c.rendered.isEmpty());
        QVERIFY(c.failed.contains(bad));
        QVERIFY(c.failed.contains(tooBig));
        QVERIFY(c.failed.contains(missing));
        for (const QString& m : std::as_const(c.failMessages))
            QVERIFY(!m.isEmpty());
        const QList<QVariant> first = failedSpy.at(c.failed.indexOf(bad));
        QCOMPARE(first.at(1).toULongLong(), quint64(5));
        QCOMPARE(first.at(2).toInt(), 99);
        QVERIFY(!c.wrongThread);
    }

    void destructionWithPendingJobsIsSafe()
    {
        auto opened = PdfDocumentFactory::open(m_samplePath);
        QVERIFY(opened.ok());
        std::weak_ptr<IPdfDocument> weakDoc = opened.value();
        {
            PdfDocumentPtr doc = opened.value();
            opened = Error{ErrorCode::Unknown, QString()}; // drop the Result's reference
            auto renderer = std::make_unique<PdfRenderer>();
            renderer->setMaxThreads(4);
            QSignalSpy spy(renderer.get(), &PdfRenderer::pageRendered);
            for (int i = 0; i < 60; ++i)
                renderer->request(makeRequest(doc, i % 6, RenderPriority::Prefetch, 1, QSize(200 + i, 260)));
            doc.reset();
            QTest::qWait(5); // let some jobs start
            renderer.reset(); // cancels queued, waits for running
        }
        // Results posted before destruction are discarded with the object.
        QCoreApplication::processEvents();
        QVERIFY(weakDoc.expired()); // no job kept the document alive

        // Same with a job blocked inside renderPage: the destructor cancels
        // its token and waits for it.
        auto fake = std::make_shared<GatedDocument>();
        fake->setGated(true);
        {
            PdfRenderer renderer;
            renderer.setMaxThreads(2);
            for (int p = 0; p < 10; ++p)
                renderer.request(makeRequest(fake, p));
            QVERIFY(fake->waitEntered(2));
        }
        QCOMPARE(fake->cancelledInside(), 2);
        QVERIFY(fake->renderedPages().isEmpty());
        QCOMPARE(fake.use_count(), 1L);
    }
};

QTEST_MAIN(TestPdfRenderer)
#include "tst_pdfrenderer.moc"
