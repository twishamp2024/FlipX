// PdfSearchEngine: streamed batches, wrap-around order, cancellation.

#include "PdfFixtureBuilder.h"
#include "TestHelpers.h"

#include "pdf/PdfSearchEngine.h"
#include "pdf/pdfium/PdfiumLibrary.h"

#include <QSignalSpy>
#include <QTest>
#include <QThread>

#include <memory>
#include <optional>

using namespace flipx;

namespace {

struct Recorder {
    QList<quint64> startedIds;
    QList<QPair<quint64, QList<PdfSearchHit>>> batches;
    QList<QPair<int, int>> progress;
    QList<quint64> finishedIds;
    QList<int> finishedTotals;
    QList<bool> finishedCancelled;
    bool wrongThread = false;

    void attach(PdfSearchEngine& e)
    {
        const auto check = [this] {
            if (QThread::currentThread() != qApp->thread())
                wrongThread = true;
        };
        QObject::connect(&e, &PdfSearchEngine::started, &e, [this, check](quint64 id, const QString&) {
            check();
            startedIds.append(id);
        });
        QObject::connect(&e, &PdfSearchEngine::hitsFound, &e,
                         [this, check](quint64 id, const QList<PdfSearchHit>& hits) {
                             check();
                             batches.append({id, hits});
                         });
        QObject::connect(&e, &PdfSearchEngine::progress, &e, [this, check](quint64, int searched, int count) {
            check();
            progress.append({searched, count});
        });
        QObject::connect(&e, &PdfSearchEngine::finished, &e, [this, check](quint64 id, int total, bool cancelled) {
            check();
            finishedIds.append(id);
            finishedTotals.append(total);
            finishedCancelled.append(cancelled);
        });
    }

    QList<int> batchPages(quint64 id) const
    {
        QList<int> pages;
        for (const auto& b : batches) {
            if (b.first == id)
                pages.append(b.second.first().page);
        }
        return pages;
    }
};

} // namespace

class TestPdfSearchEngine : public QObject {
    Q_OBJECT

private:
    PdfDocumentPtr m_doc;  // sampleBook(6): "needle" x2 on page 2, "Needle" on page 4
    PdfDocumentPtr m_big;  // 120 pages, "needle" on every page

private slots:
    void initTestCase()
    {
        const QString sample = test::tempFile(QStringLiteral("search/sample.pdf"));
        QVERIFY(PdfFixtureBuilder::sampleBook(6).writeTo(sample));
        auto a = PdfDocumentFactory::open(sample);
        QVERIFY(a.ok());
        m_doc = a.value();

        PdfFixtureBuilder big;
        for (int i = 0; i < 120; ++i)
            big.addTextPage({QStringLiteral("Big page %1 has a needle.").arg(i + 1)});
        const QString bigPath = test::tempFile(QStringLiteral("search/big.pdf"));
        QVERIFY(big.writeTo(bigPath));
        auto b = PdfDocumentFactory::open(bigPath);
        QVERIFY(b.ok());
        m_big = b.value();
    }

    void cleanupTestCase()
    {
        m_doc.reset();
        m_big.reset();
    }

    void streamsOneBatchPerPage()
    {
        PdfSearchEngine engine;
        Recorder r;
        r.attach(engine);
        QVERIFY(!engine.isRunning());

        engine.start(m_doc, QStringLiteral("needle"));
        const quint64 id = engine.currentSearchId();
        QVERIFY(id != 0);
        QVERIFY(engine.isRunning());
        QCOMPARE(r.startedIds, QList<quint64>{id}); // started is emitted synchronously

        QTRY_COMPARE_WITH_TIMEOUT(r.finishedIds.size(), 1, 10000);
        QCOMPARE(r.finishedIds.first(), id);
        QCOMPARE(r.finishedTotals.first(), 3);
        QCOMPARE(r.finishedCancelled.first(), false);
        QVERIFY(!engine.isRunning());
        QVERIFY(!r.wrongThread);

        QCOMPARE(r.batches.size(), 2);
        QCOMPARE(r.batchPages(id), (QList<int>{2, 4}));
        QCOMPARE(r.batches.at(0).second.size(), 2);
        QCOMPARE(r.batches.at(1).second.size(), 1);
        for (const auto& b : std::as_const(r.batches)) {
            for (const PdfSearchHit& hit : b.second) {
                QCOMPARE(hit.page, b.second.first().page); // one page per batch
                QCOMPARE(hit.charCount, 6);
                QVERIFY(!hit.rects.isEmpty());
                QVERIFY(hit.context.contains(QStringLiteral("eedle")));
            }
        }

        QCOMPARE(r.progress.size(), 6);
        for (int i = 0; i < r.progress.size(); ++i)
            QCOMPARE(r.progress.at(i), qMakePair(i + 1, 6));
    }

    void wrapsAroundFromStartPage()
    {
        PdfSearchEngine engine;
        Recorder r;
        r.attach(engine);

        engine.start(m_doc, QStringLiteral("needle"), SearchFlag::None, 3);
        const quint64 first = engine.currentSearchId();
        QTRY_COMPARE_WITH_TIMEOUT(r.finishedIds.size(), 1, 10000);
        QCOMPARE(r.batchPages(first), (QList<int>{4, 2})); // 3,4,5,0,1,2
        QCOMPARE(r.finishedTotals.last(), 3);

        engine.start(m_doc, QStringLiteral("needle"), SearchFlag::None, 9); // 9 % 6 == 3
        const quint64 second = engine.currentSearchId();
        QVERIFY(second != first);
        QTRY_COMPARE_WITH_TIMEOUT(r.finishedIds.size(), 2, 10000);
        QCOMPARE(r.batchPages(second), (QList<int>{4, 2}));

        engine.start(m_doc, QStringLiteral("needle"), SearchFlag::MatchCase, -1); // -1 -> page 5
        const quint64 third = engine.currentSearchId();
        QTRY_COMPARE_WITH_TIMEOUT(r.finishedIds.size(), 3, 10000);
        QCOMPARE(r.batchPages(third), QList<int>{2});
        QCOMPARE(r.finishedTotals.last(), 2);

        // Big document: pages come back in scan order starting at 100.
        engine.start(m_big, QStringLiteral("needle"), SearchFlag::WholeWord, 100);
        const quint64 fourth = engine.currentSearchId();
        QTRY_COMPARE_WITH_TIMEOUT(r.finishedIds.size(), 4, 20000);
        const QList<int> pages = r.batchPages(fourth);
        QCOMPARE(pages.size(), 120);
        for (int i = 0; i < pages.size(); ++i)
            QCOMPARE(pages.at(i), (100 + i) % 120);
        QCOMPARE(r.finishedTotals.last(), 120);
    }

    void cancelStopsTheSearch()
    {
        PdfSearchEngine engine;
        Recorder r;
        r.attach(engine);

        quint64 id = 0;
        {
            // Hold the engine lock so the worker blocks on its first page;
            // the cancellation is then guaranteed to happen mid-search.
            pdfium::PdfiumLock lock;
            engine.start(m_big, QStringLiteral("needle"));
            id = engine.currentSearchId();
            QTest::qSleep(20);
            engine.cancel();
            QVERIFY(!engine.isRunning());
        }
        QTRY_COMPARE_WITH_TIMEOUT(r.finishedIds.size(), 1, 10000);
        QCOMPARE(r.finishedIds.first(), id);
        QCOMPARE(r.finishedCancelled.first(), true);
        QVERIFY(r.finishedTotals.first() <= 1);
        QVERIFY(r.batches.isEmpty()); // nothing is delivered after cancel()
        QVERIFY(!engine.isRunning());
    }

    void restartSupersedesPreviousSearch()
    {
        PdfSearchEngine engine;
        Recorder r;
        r.attach(engine);

        quint64 first = 0;
        quint64 second = 0;
        {
            pdfium::PdfiumLock lock;
            engine.start(m_big, QStringLiteral("needle"));
            first = engine.currentSearchId();
            engine.start(m_doc, QStringLiteral("needle"));
            second = engine.currentSearchId();
        }
        QVERIFY(first != second);
        QTRY_COMPARE_WITH_TIMEOUT(r.finishedIds.size(), 2, 20000);
        QCOMPARE(r.finishedIds, (QList<quint64>{first, second}));
        QCOMPARE(r.finishedCancelled, (QList<bool>{true, false}));
        QCOMPARE(r.finishedTotals.last(), 3);
        QVERIFY(r.batchPages(first).isEmpty());
        QCOMPARE(r.batchPages(second), (QList<int>{2, 4}));
        QCOMPARE(r.startedIds, (QList<quint64>{first, second}));
    }

    void emptyQueryFinishesWithZero()
    {
        PdfSearchEngine engine;
        Recorder r;
        r.attach(engine);

        engine.start(m_doc, QString());
        QTRY_COMPARE_WITH_TIMEOUT(r.finishedIds.size(), 1, 5000);
        QCOMPARE(r.finishedTotals.first(), 0);
        QCOMPARE(r.finishedCancelled.first(), false);

        engine.start(m_doc, QStringLiteral("  \t "));
        QTRY_COMPARE_WITH_TIMEOUT(r.finishedIds.size(), 2, 5000);
        QCOMPARE(r.finishedTotals.last(), 0);

        engine.start(nullptr, QStringLiteral("needle"));
        QTRY_COMPARE_WITH_TIMEOUT(r.finishedIds.size(), 3, 5000);
        QCOMPARE(r.finishedTotals.last(), 0);

        engine.start(m_doc, QStringLiteral("zebra"));
        QTRY_COMPARE_WITH_TIMEOUT(r.finishedIds.size(), 4, 5000);
        QCOMPARE(r.finishedTotals.last(), 0);
        QCOMPARE(r.finishedCancelled.last(), false);

        QVERIFY(r.batches.isEmpty());
        QCOMPARE(r.startedIds.size(), 4);
        QVERIFY(!engine.isRunning());
    }

    void destructionWhileRunningIsSafe()
    {
        std::weak_ptr<IPdfDocument> weak = m_big;
        bool gotSignal = false;
        {
            auto engine = std::make_unique<PdfSearchEngine>();
            connect(engine.get(), &PdfSearchEngine::hitsFound, this, [&gotSignal] { gotSignal = true; });
            connect(engine.get(), &PdfSearchEngine::finished, this, [&gotSignal] { gotSignal = true; });
            engine->start(m_big, QStringLiteral("needle"));
            QTest::qSleep(5);
            engine.reset(); // cancels and waits for the worker
        }
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        QVERIFY(!gotSignal);
        QCOMPARE(weak.use_count(), 1L); // only the fixture still holds the document
    }
};

QTEST_MAIN(TestPdfSearchEngine)
#include "tst_pdfsearchengine.moc"
