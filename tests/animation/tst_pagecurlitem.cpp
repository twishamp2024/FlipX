// PageCurlItem in a real window: layout, static rendering, the curl mesh
// mid-turn and pointer input. Frames are read back with grabWindow().
//
// The window uses the platform's default graphics API (Direct3D 11 on
// Windows). If the scene graph runs on the software adaptation the curl is
// unavailable by design, and the curl assertions are skipped.
#include "animation/AnimationController.h"
#include "animation/PageCurlItem.h"
#include "animation/PageImageSource.h"

#include <QGuiApplication>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QSignalSpy>
#include <QTest>

#include <cmath>
#include <memory>

using namespace flipx;
using State = AnimationController::State;

namespace {

constexpr int kPageCount = 6;
const QSizeF kPagePt(400, 560);

// Distinct, saturated colours so every page is identifiable in a frame.
QColor pageColor(int page)
{
    static const QColor colors[kPageCount] = {
        QColor(220, 40, 40),  // 0 red
        QColor(40, 170, 60),  // 1 green
        QColor(40, 70, 220),  // 2 blue
        QColor(235, 200, 30), // 3 yellow
        QColor(200, 40, 200), // 4 magenta
        QColor(30, 200, 210), // 5 cyan
    };
    return page >= 0 && page < kPageCount ? colors[page] : QColor(Qt::black);
}

class SolidSource : public PageImageSource {
public:
    using PageImageSource::PageImageSource;
    int pageCount() const override { return kPageCount; }
    QSizeF pageSize(int) const override { return kPagePt; }
    QImage image(int page, QSize desiredPixelSize, ImageUrgency) override
    {
        ++requests;
        QImage img(desiredPixelSize.boundedTo(QSize(2048, 2048)), QImage::Format_RGB32);
        img.fill(pageColor(page));
        return img;
    }
    int requests = 0;
};

// Double-page spreads: {-1,0} {1,2} {3,4} {5,-1}.
std::optional<Spread> resolveDouble(const Spread& from, TurnDirection direction)
{
    const int lo = from.lowest();
    if (lo < 0)
        return std::nullopt;
    const int base = (lo == 0) ? 0 : (lo % 2 == 1 ? lo : lo - 1); // first page of the spread (0 for the cover)
    int nextFirst = 0;
    if (direction == TurnDirection::Forward)
        nextFirst = (base == 0) ? 1 : base + 2;
    else
        nextFirst = (base == 0) ? -1 : base - 2;
    if (nextFirst == -1)
        return lo == 0 ? std::nullopt : std::optional<Spread>(Spread{-1, 0});
    if (nextFirst < 0 || nextFirst >= kPageCount)
        return std::nullopt;
    return Spread{nextFirst, nextFirst + 1 < kPageCount ? nextFirst + 1 : -1};
}

std::optional<Spread> resolveSingle(const Spread& from, TurnDirection direction)
{
    const int next = from.first + (direction == TurnDirection::Forward ? 1 : -1);
    if (from.first < 0 || next < 0 || next >= kPageCount)
        return std::nullopt;
    return Spread{next, -1};
}

bool near(QRgb px, const QColor& c, int tol)
{
    return std::abs(qRed(px) - c.red()) <= tol && std::abs(qGreen(px) - c.green()) <= tol
        && std::abs(qBlue(px) - c.blue()) <= tol;
}

int countNear(const QImage& img, const QRectF& itemRect, qreal dpr, const QColor& c, int tol)
{
    const QRect r = QRectF(itemRect.topLeft() * dpr, itemRect.size() * dpr).toAlignedRect().intersected(img.rect());
    int n = 0;
    for (int y = r.top(); y <= r.bottom(); y += 2)
        for (int x = r.left(); x <= r.right(); x += 2)
            n += near(img.pixel(x, y), c, tol) ? 1 : 0;
    return n;
}

} // namespace

class TestPageCurlItem : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<QQuickWindow> m_window;
    std::unique_ptr<SolidSource> m_source;
    std::unique_ptr<AnimationController> m_controller;
    PageCurlItem* m_item = nullptr; // owned by the window's content item

    qreal dpr() const { return m_window->effectiveDevicePixelRatio(); }

    QImage grab()
    {
        QImage img = m_window->grabWindow();
        return img.convertToFormat(QImage::Format_RGB32);
    }

    QRgb pixelAt(const QImage& img, QPointF itemPos) const
    {
        const QPoint p = (itemPos * dpr()).toPoint();
        return img.pixel(std::clamp(p.x(), 0, img.width() - 1), std::clamp(p.y(), 0, img.height() - 1));
    }

    bool curlAvailable() const
    {
        // Ask the window for the backend it actually runs on: QQuickWindow::graphicsApi()
        // only reports the requested API, and Qt falls back to the software
        // adaptation when no GPU context can be created (headless CI).
        QSGRendererInterface::GraphicsApi api = QQuickWindow::graphicsApi();
        if (QSGRendererInterface* ri = m_window->rendererInterface())
            api = ri->graphicsApi();
        return m_item->curlSupported() && api != QSGRendererInterface::Software
            && api != QSGRendererInterface::OpenVG;
    }

private slots:
    void initTestCase()
    {
        qRegisterMetaType<flipx::Spread>();
        qRegisterMetaType<flipx::turn::Direction>();
    }

    void init()
    {
        m_source = std::make_unique<SolidSource>();
        m_controller = std::make_unique<AnimationController>();
        m_controller->setManualClock(true);
        m_controller->setSpreadResolver(resolveDouble);
        m_controller->setPageAspect(kPagePt.height() / kPagePt.width());
        m_controller->setCurrentSpread(Spread{1, 2});

        m_window = std::make_unique<QQuickWindow>();
        m_window->setColor(Qt::white);
        m_window->resize(900, 640);
        m_item = new PageCurlItem(m_window->contentItem());
        m_item->setSize(QSizeF(900, 640));
        m_item->setSource(m_source.get());
        m_item->setController(m_controller.get());
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
    }

    void cleanup()
    {
        m_window.reset(); // deletes the item and its scene graph
        m_item = nullptr;
        m_controller.reset();
        m_source.reset();
    }

    void pageRectsAreSane()
    {
        const QRectF first = m_item->firstPageRect();
        const QRectF second = m_item->secondPageRect();
        const QRectF book = m_item->bookRect();
        QVERIFY(!first.isEmpty());
        QVERIFY(!second.isEmpty());
        QCOMPARE(book, first.united(second));
        QVERIFY2(QRectF(0, 0, 900, 640).contains(book), qPrintable(QStringLiteral("book=%1,%2 %3x%4 dpr=%5").arg(book.x()).arg(book.y()).arg(book.width()).arg(book.height()).arg(m_window->effectiveDevicePixelRatio())));
        // Pages meet at the centre spine and keep the page aspect ratio.
        QVERIFY(std::abs(first.right() - second.left()) < 1e-6);
        QVERIFY(std::abs(first.right() - 450) <= 1.0);
        QVERIFY(std::abs(first.height() / first.width() - kPagePt.height() / kPagePt.width()) < 0.01);
        QCOMPARE(first.size(), second.size());
        // Fits the item in one dimension.
        QVERIFY(std::abs(book.height() - 640) <= 1.0 || std::abs(book.width() - 900) <= 1.0);

        QCOMPARE(m_item->pageAt(first.center()), 1);
        QCOMPARE(m_item->pageAt(second.center()), 2);
        QCOMPARE(m_item->pageAt(QPointF(1, 1)), -1);
        const QPointF n = m_item->mapToPage(second.topLeft() + QPointF(second.width() / 4, second.height() / 2));
        QVERIFY(std::abs(n.x() - 0.25) < 1e-6 && std::abs(n.y() - 0.5) < 1e-6);
        QCOMPARE(m_item->mapToPage(QPointF(1, 1)), QPointF(-1, -1));

        // Single-page layout: one centred page; the first rect is the page.
        QSignalSpy rects(m_item, &PageCurlItem::pageRectsChanged);
        m_controller->setSpreadResolver(resolveSingle);
        m_item->setDoublePage(false);
        m_controller->setCurrentSpread(Spread{2, -1});
        QVERIFY(rects.count() >= 1);
        QVERIFY(m_item->secondPageRect().isEmpty());
        QVERIFY(std::abs(m_item->firstPageRect().center().x() - 450) <= 1.0);
        QCOMPARE(m_item->pageAt(m_item->firstPageRect().center()), 2);
    }

    void idleFrameShowsCurrentSpread()
    {
        const QImage img = grab();
        QVERIFY(!img.isNull());
        const QRectF first = m_item->firstPageRect();
        const QRectF second = m_item->secondPageRect();
        QVERIFY2(near(pixelAt(img, first.center()), pageColor(1), 8), "left page shows page 1");
        QVERIFY2(near(pixelAt(img, second.center()), pageColor(2), 8), "right page shows page 2");
        // Outside the book: window background.
        QVERIFY(near(pixelAt(img, QPointF(3, 3)), QColor(Qt::white), 3) || m_item->bookRect().contains(QPointF(3, 3)));
        // Neighbour spreads were requested ahead of a turn (pages 0, 3, 4).
        QVERIFY(m_source->requests >= 5);
    }

    void midTurnFrameShowsCurl()
    {
        if (!curlAvailable())
            QSKIP("Scene graph runs on the software backend: no page curl by design");
        const QImage idle = grab();

        QVERIFY(m_controller->requestTurn(TurnDirection::Forward));
        m_controller->advance(m_controller->turnDurationMs() / 2);
        QVERIFY(std::abs(m_controller->modelProgress() - 0.5) < 0.05);
        const QImage mid = grab();
        QCOMPARE(mid.size(), idle.size());
        QVERIFY(mid != idle);

        // Forward double-page turn (A = {1,2}, B = {3,4}): left static = 1,
        // revealed right = 4, turning front = 2, back = 3.
        const QRectF first = m_item->firstPageRect();
        const QRectF second = m_item->secondPageRect();
        const QRectF book = m_item->bookRect();
        QVERIFY(near(pixelAt(mid, first.topLeft() + QPointF(first.width() * 0.3, first.height() * 0.15)),
                     pageColor(1), 10));
        const int back = countNear(mid, book, dpr(), pageColor(3), 14);
        const int revealed = countNear(mid, second, dpr(), pageColor(4), 14);
        const int front = countNear(mid, second, dpr(), pageColor(2), 14);
        QVERIFY2(back > 500, qPrintable(QStringLiteral("back of the turning page visible (%1 px)").arg(back)));
        QVERIFY2(revealed > 500, qPrintable(QStringLiteral("next right page revealed (%1 px)").arg(revealed)));
        QVERIFY2(front > 500, qPrintable(QStringLiteral("front of turning page visible (%1 px)").arg(front)));
        // The bottom-right corner was lifted: the revealed page shows there.
        const QPointF corner = second.bottomRight() - QPointF(6, 6);
        const QRgb cpx = pixelAt(mid, corner);
        QVERIFY2(!near(cpx, pageColor(2), 14), "corner was lifted away");

        // Finish: the new spread is displayed statically.
        m_controller->finishNow();
        QCOMPARE(m_controller->currentSpread(), (Spread{3, 4}));
        const QImage done = grab();
        QVERIFY(near(pixelAt(done, first.center()), pageColor(3), 8));
        QVERIFY(near(pixelAt(done, second.center()), pageColor(4), 8));
    }

    void backwardTurnShowsCurl()
    {
        if (!curlAvailable())
            QSKIP("Scene graph runs on the software backend: no page curl by design");
        QVERIFY(m_controller->requestTurn(TurnDirection::Backward));
        m_controller->advance(m_controller->turnDurationMs() / 2);
        const QImage mid = grab();
        // Backward (A = {-1,0}, B = {1,2}): left static = A.first (empty),
        // revealed right = B.second = 2, front = A.second = 0, back = B.first = 1.
        const QRectF book = m_item->bookRect();
        QVERIFY(countNear(mid, book, dpr(), pageColor(0), 14) > 500);
        QVERIFY(countNear(mid, book, dpr(), pageColor(1), 14) > 500);
        QVERIFY(countNear(mid, book, dpr(), pageColor(2), 14) > 500);
        while (m_controller->isBusy())
            m_controller->advance(16);
        QCOMPARE(m_controller->currentSpread(), (Spread{-1, 0}));
    }

    void singlePageTurnFadesFlap()
    {
        if (!curlAvailable())
            QSKIP("Scene graph runs on the software backend: no page curl by design");
        m_controller->setSpreadResolver(resolveSingle);
        m_item->setDoublePage(false);
        m_controller->setCurrentSpread(Spread{2, -1});
        const QRectF page = m_item->firstPageRect();
        QVERIFY(near(pixelAt(grab(), page.center()), pageColor(2), 8));

        QVERIFY(m_controller->requestTurn(TurnDirection::Forward));
        m_controller->advance(m_controller->turnDurationMs() / 2);
        const QImage mid = grab();
        QVERIFY(countNear(mid, page, dpr(), pageColor(3), 14) > 500); // revealed next page
        QVERIFY(countNear(mid, page, dpr(), pageColor(2), 14) > 500); // turning page front
        m_controller->finishNow();
        QVERIFY(near(pixelAt(grab(), page.center()), pageColor(3), 8));
    }

    void mouseDragFromCornerStartsDragging()
    {
        const QRectF second = m_item->secondPageRect();
        const QPoint start = (second.bottomRight() - QPointF(8, 8)).toPoint();
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, start);
        for (int i = 1; i <= 6; ++i)
            QTest::mouseMove(m_window.get(), start - QPoint(i * 12, i * 4), 5);
        if (m_item->curlSupported()) {
            QCOMPARE(m_controller->state(), State::Dragging);
            QCOMPARE(m_controller->direction(), TurnDirection::Forward);
            QCOMPARE(m_controller->corner(), GrabCorner::Bottom);
            QVERIFY(m_controller->progress() > 0.0);
            if (curlAvailable()) {
                const QImage img = grab();
                QVERIFY(countNear(img, second, dpr(), pageColor(4), 14) > 20); // revealed under the corner
            }
            // Release near where we are: below the threshold, it returns.
            QSignalSpy cancelled(m_controller.get(), &AnimationController::turnCancelled);
            QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, start - QPoint(72, 24), 200);
            QCOMPARE(m_controller->state(), State::Returning);
            while (m_controller->isBusy())
                m_controller->advance(16);
            QCOMPARE(cancelled.count(), 1);
            QCOMPARE(m_controller->currentSpread(), (Spread{1, 2}));
        } else {
            // Without curl support a drag is a swipe that turns instantly.
            QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, start - QPoint(72, 24));
        }
    }

    void clickTurnsAndBlockedTurnAtEnd()
    {
        const QRectF second = m_item->secondPageRect();
        QSignalSpy started(m_controller.get(), &AnimationController::turnStarted);
        QTest::mouseClick(m_window.get(), Qt::LeftButton, {}, second.center().toPoint());
        QCOMPARE(started.count(), 1);
        m_controller->finishNow();
        QCOMPARE(m_controller->currentSpread(), (Spread{3, 4}));

        m_controller->setCurrentSpread(Spread{5, -1});
        QSignalSpy blocked(m_item, &PageCurlItem::blockedTurn);
        // {5,-1}: the left page is 5, the right slot is empty but still laid
        // out; a click on the right half cannot turn forward.
        const QRectF first = m_item->firstPageRect();
        QVERIFY(!first.isEmpty());
        const QPointF right(first.right() + first.width() / 2, first.center().y());
        QTest::mouseClick(m_window.get(), Qt::LeftButton, {}, right.toPoint(), 30);
        QCOMPARE(blocked.count(), 1);
        QCOMPARE(blocked.at(0).at(0).value<TurnDirection>(), TurnDirection::Forward);
    }

    void interactiveFalseIgnoresInput()
    {
        m_item->setInteractive(false);
        QSignalSpy started(m_controller.get(), &AnimationController::turnStarted);
        QTest::mouseClick(m_window.get(), Qt::LeftButton, {}, m_item->secondPageRect().center().toPoint());
        QCOMPARE(started.count(), 0);
    }

    void robustAgainstResizeAndResetMidTurn()
    {
        QVERIFY(m_controller->requestTurn(TurnDirection::Forward));
        m_controller->advance(200);
        (void)grab();
        m_window->resize(500, 700);
        m_item->setSize(QSizeF(500, 700));
        m_controller->advance(100);
        const QImage resized = grab();
        QVERIFY(!resized.isNull());
        QVERIFY(m_item->bookRect().width() <= 500.5);
        emit m_source->sourceReset();
        m_controller->advance(100);
        QVERIFY(!grab().isNull());
        m_item->setQuality(QStringLiteral("low"));
        m_item->setPageShadows(false);
        m_controller->advance(100);
        QVERIFY(!grab().isNull());
        while (m_controller->isBusy())
            m_controller->advance(16);
        QCOMPARE(m_controller->currentSpread(), (Spread{3, 4}));
        // Source goes away entirely.
        m_source.reset();
        QVERIFY(!grab().isNull());
        QVERIFY(m_item->firstPageRect().isEmpty());
    }

    void windowCloseMidTurn()
    {
        QVERIFY(m_controller->requestTurn(TurnDirection::Forward));
        m_controller->advance(200);
        (void)grab();
        m_window->close();
        m_window.reset(); // destroys item + scene graph mid-turn
        m_item = nullptr;
        m_controller->advance(50); // the controller keeps working without a view
        m_controller->finishNow();
        QCOMPARE(m_controller->currentSpread(), (Spread{3, 4}));
    }
};

QTEST_MAIN(TestPageCurlItem)
#include "tst_pagecurlitem.moc"
