// AnimationController: the page-turn state machine, on a manual clock.
#include "animation/AnimationController.h"

#include <QSignalSpy>
#include <QTest>

using namespace flipx;
using State = AnimationController::State;

namespace {

constexpr int kPages = 10;

// Single-page spreads {i, -1}, pages 0..kPages-1.
std::optional<Spread> resolveSingle(const Spread& from, TurnDirection direction)
{
    const int next = from.first + (direction == TurnDirection::Forward ? 1 : -1);
    if (from.first < 0 || next < 0 || next >= kPages)
        return std::nullopt;
    return Spread{next, -1};
}

Spread single(int page) { return Spread{page, -1}; }

} // namespace

class TestAnimationController : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<AnimationController> m_c;

    // Advances in 16 ms frames until idle; returns the elapsed time.
    int runUntilIdle(int maxMs = 20000, QList<qreal>* progress = nullptr, QList<qreal>* model = nullptr)
    {
        int elapsed = 0;
        // Sample every progress update made while a turn is in flight
        // (including the final p = 1 frame emitted just before completion).
        QMetaObject::Connection conn = QObject::connect(m_c.get(), &AnimationController::progressChanged, m_c.get(), [&] {
            if (!m_c->isBusy())
                return;
            if (progress)
                progress->append(m_c->progress());
            if (model)
                model->append(m_c->modelProgress());
        });
        while (m_c->isBusy() && elapsed < maxMs) {
            m_c->advance(16);
            elapsed += 16;
        }
        QObject::disconnect(conn);
        return elapsed;
    }

private slots:
    void init()
    {
        qRegisterMetaType<flipx::Spread>();
        qRegisterMetaType<flipx::turn::Direction>();
        m_c = std::make_unique<AnimationController>();
        m_c->setManualClock(true);
        m_c->setSpreadResolver(resolveSingle);
        m_c->setPageAspect(1.3);
        m_c->setCurrentSpread(single(0));
    }

    void cleanup() { m_c.reset(); }

    void forwardTurnCompletes()
    {
        QSignalSpy started(m_c.get(), &AnimationController::turnStarted);
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        QSignalSpy cancelled(m_c.get(), &AnimationController::turnCancelled);
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        QCOMPARE(m_c->state(), State::Completing);
        QCOMPARE(started.count(), 1);
        QCOMPARE(started.at(0).at(1).value<Spread>(), single(0));
        QCOMPARE(started.at(0).at(2).value<Spread>(), single(1));
        QCOMPARE(m_c->targetSpread(), single(1));
        QCOMPARE(m_c->currentSpread(), single(0));

        QList<qreal> progress;
        QList<qreal> model;
        const int elapsed = runUntilIdle(20000, &progress, &model);
        QVERIFY(progress.size() > 10);
        for (int i = 1; i < progress.size(); ++i)
            QVERIFY2(progress[i] >= progress[i - 1], "progress must be monotonic");
        QVERIFY(progress.first() < 0.1);
        QCOMPARE(progress.last(), 1.0);
        QCOMPARE(model, progress); // forward: model progress == progress
        QVERIFY(elapsed >= m_c->turnDurationMs() - 16 && elapsed <= m_c->turnDurationMs() + 32);

        QCOMPARE(completed.count(), 1);
        QCOMPARE(completed.at(0).at(0).value<TurnDirection>(), TurnDirection::Forward);
        QCOMPARE(completed.at(0).at(1).value<Spread>(), single(1));
        QCOMPARE(cancelled.count(), 0);
        QCOMPARE(m_c->currentSpread(), single(1));
        QCOMPARE(m_c->state(), State::Idle);
        QCOMPARE(m_c->progress(), 0.0);
    }

    void backwardTurnCompletes()
    {
        m_c->setCurrentSpread(single(5));
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        QVERIFY(m_c->requestTurn(TurnDirection::Backward));
        QCOMPARE(m_c->direction(), TurnDirection::Backward);
        QCOMPARE(m_c->modelProgress(), 1.0);
        QList<qreal> progress;
        QList<qreal> model;
        runUntilIdle(20000, &progress, &model);
        for (int i = 1; i < model.size(); ++i)
            QVERIFY(model[i] <= model[i - 1]);
        QCOMPARE(progress.last(), 1.0);
        QCOMPARE(model.last(), 0.0);
        QCOMPARE(completed.count(), 1);
        QCOMPARE(completed.at(0).at(0).value<TurnDirection>(), TurnDirection::Backward);
        QCOMPARE(m_c->currentSpread(), single(4));
    }

    void curlPointFollowsCanonicalPath()
    {
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        QCOMPARE(m_c->corner(), GrabCorner::Bottom);
        m_c->advance(m_c->turnDurationMs() / 2);
        const QPointF c = m_c->curlPoint();
        QVERIFY(qAbs(m_c->modelProgress() - 0.5) < 0.02);
        QVERIFY(qAbs(c.x() - (1.0 - 2.0 * m_c->modelProgress())) < 1e-6);
        QVERIFY(c.y() < 1.0); // lifted toward the centre mid-turn
    }

    void dragBelowThresholdReturns()
    {
        QSignalSpy started(m_c.get(), &AnimationController::turnStarted);
        QSignalSpy cancelled(m_c.get(), &AnimationController::turnCancelled);
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        QVERIFY(m_c->beginDrag(TurnDirection::Forward, GrabCorner::Bottom, QPointF(1.0, 1.0)));
        QCOMPARE(m_c->state(), State::Dragging);
        QCOMPARE(started.count(), 1);
        m_c->updateDrag(QPointF(0.8, 0.95));
        QVERIFY(qAbs(m_c->progress() - 0.1) < 1e-6);
        QCOMPARE(m_c->curlPoint(), QPointF(0.8, 0.95));
        m_c->endDrag(0.0);
        QCOMPARE(m_c->state(), State::Returning);
        runUntilIdle();
        QCOMPARE(cancelled.count(), 1);
        QCOMPARE(completed.count(), 0);
        QCOMPARE(m_c->currentSpread(), single(0));
    }

    void dragAboveThresholdCompletes()
    {
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        QVERIFY(m_c->beginDrag(TurnDirection::Forward, GrabCorner::Bottom, QPointF(0.95, 0.98)));
        m_c->updateDrag(QPointF(-0.2, 0.9));
        QVERIFY(m_c->progress() >= m_c->turnThreshold());
        m_c->endDrag(0.0);
        QCOMPARE(m_c->state(), State::Completing);
        QList<qreal> progress;
        runUntilIdle(20000, &progress);
        for (int i = 1; i < progress.size(); ++i)
            QVERIFY(progress[i] >= progress[i - 1]);
        QCOMPARE(completed.count(), 1);
        QCOMPARE(m_c->currentSpread(), single(1));
    }

    void edgeDragKeepsGrabOffset()
    {
        // Grabbing mid-page must not make the page jump to the pointer.
        QVERIFY(m_c->beginDrag(TurnDirection::Forward, GrabCorner::Edge, QPointF(0.5, 0.4)));
        QCOMPARE(m_c->corner(), GrabCorner::Edge);
        QCOMPARE(m_c->progress(), 0.0);
        m_c->updateDrag(QPointF(0.3, 0.7));
        QVERIFY(qAbs(m_c->curlPoint().x() - 0.8) < 1e-9);
        QVERIFY(qAbs(m_c->curlPoint().y() - 0.4) < 1e-9); // vertical fold: y is fixed
        m_c->abort();
    }

    void flingCompletes()
    {
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        QVERIFY(m_c->beginDrag(TurnDirection::Forward, GrabCorner::Bottom, QPointF(1.0, 1.0)));
        m_c->updateDrag(QPointF(0.7, 1.0));
        QVERIFY(m_c->progress() < m_c->turnThreshold());
        m_c->endDrag(-2.0); // fast toward the spine
        QCOMPARE(m_c->state(), State::Completing);
        runUntilIdle();
        QCOMPARE(completed.count(), 1);
    }

    void flingBackReturns()
    {
        QSignalSpy cancelled(m_c.get(), &AnimationController::turnCancelled);
        QVERIFY(m_c->beginDrag(TurnDirection::Forward, GrabCorner::Bottom, QPointF(1.0, 1.0)));
        m_c->updateDrag(QPointF(-0.3, 0.9));
        QVERIFY(m_c->progress() > m_c->turnThreshold());
        m_c->endDrag(2.0); // flung back outward
        QCOMPARE(m_c->state(), State::Returning);
        runUntilIdle();
        QCOMPARE(cancelled.count(), 1);
    }

    void backwardDrag()
    {
        m_c->setCurrentSpread(single(3));
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        QVERIFY(m_c->beginDrag(TurnDirection::Backward, GrabCorner::Bottom, QPointF(-1.0, 1.0)));
        QCOMPARE(m_c->progress(), 0.0);
        QCOMPARE(m_c->modelProgress(), 1.0);
        m_c->updateDrag(QPointF(0.2, 0.9));
        QVERIFY(qAbs(m_c->progress() - 0.6) < 1e-6);
        m_c->endDrag(0.0);
        runUntilIdle();
        QCOMPARE(completed.count(), 1);
        QCOMPARE(m_c->currentSpread(), single(2));
    }

    void cancelMidTurn()
    {
        QSignalSpy cancelled(m_c.get(), &AnimationController::turnCancelled);
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        m_c->advance(250);
        const qreal reached = m_c->progress();
        QVERIFY(reached > 0.1);
        m_c->cancel();
        QCOMPARE(m_c->state(), State::Returning);
        QList<qreal> progress;
        runUntilIdle(20000, &progress);
        for (int i = 1; i < progress.size(); ++i)
            QVERIFY(progress[i] <= progress[i - 1]);
        QCOMPARE(cancelled.count(), 1);
        QCOMPARE(completed.count(), 0);
        QCOMPARE(m_c->currentSpread(), single(0));
    }

    void rapidNavigationQueues()
    {
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        QSignalSpy started(m_c.get(), &AnimationController::turnStarted);
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        m_c->advance(32);
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        QCOMPARE(m_c->queuedTurns(), 2);
        const int elapsed = 32 + runUntilIdle();
        QCOMPARE(completed.count(), 3);
        QCOMPARE(started.count(), 3);
        QCOMPARE(completed.at(0).at(1).value<Spread>(), single(1));
        QCOMPARE(completed.at(1).at(1).value<Spread>(), single(2));
        QCOMPARE(completed.at(2).at(1).value<Spread>(), single(3));
        QCOMPARE(m_c->currentSpread(), single(3));
        QCOMPARE(m_c->queuedTurns(), 0);
        // Queued turns run faster than three turns back to back.
        QVERIFY2(elapsed < 2 * m_c->turnDurationMs(), qPrintable(QString::number(elapsed)));
    }

    void queueIsBounded()
    {
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        for (int i = 0; i < 6; ++i)
            m_c->requestTurn(TurnDirection::Forward);
        QCOMPARE(m_c->queuedTurns(), AnimationController::kMaxQueuedTurns);
        runUntilIdle();
        QCOMPARE(completed.count(), 1 + AnimationController::kMaxQueuedTurns);
    }

    void queueStopsAtDocumentEnd()
    {
        m_c->setCurrentSpread(single(kPages - 3)); // two turns possible
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        QVERIFY(!m_c->requestTurn(TurnDirection::Forward));
        QCOMPARE(m_c->queuedTurns(), 1);
        runUntilIdle();
        QCOMPARE(m_c->currentSpread(), single(kPages - 1));
    }

    void oppositeRequestReverses()
    {
        QSignalSpy cancelled(m_c.get(), &AnimationController::turnCancelled);
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        m_c->setCurrentSpread(single(4));
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        QCOMPARE(m_c->queuedTurns(), 1);
        m_c->advance(200);
        QVERIFY(m_c->requestTurn(TurnDirection::Backward));
        QCOMPARE(m_c->state(), State::Returning);
        QCOMPARE(m_c->queuedTurns(), 0);
        runUntilIdle();
        QCOMPARE(cancelled.count(), 1);
        QCOMPARE(completed.count(), 0);
        QCOMPARE(m_c->currentSpread(), single(4));
    }

    void cannotTurnAtEnds()
    {
        QSignalSpy started(m_c.get(), &AnimationController::turnStarted);
        QVERIFY(!m_c->canTurn(TurnDirection::Backward));
        QVERIFY(m_c->canTurn(TurnDirection::Forward));
        QVERIFY(!m_c->requestTurn(TurnDirection::Backward));
        QVERIFY(!m_c->beginDrag(TurnDirection::Backward, GrabCorner::Bottom, QPointF(-1, 1)));
        QCOMPARE(m_c->state(), State::Idle);
        m_c->setCurrentSpread(single(kPages - 1));
        QVERIFY(!m_c->canTurn(TurnDirection::Forward));
        QVERIFY(!m_c->requestTurn(TurnDirection::Forward));
        QVERIFY(!m_c->neighbor(TurnDirection::Forward).has_value());
        QCOMPARE(m_c->neighbor(TurnDirection::Backward).value(), single(kPages - 2));
        QCOMPARE(started.count(), 0);

        AnimationController noResolver;
        QVERIFY(!noResolver.canTurn(TurnDirection::Forward));
        QVERIFY(!noResolver.requestTurn(TurnDirection::Forward));
    }

    void instantModeIsSynchronous()
    {
        m_c->setInstant(true);
        QSignalSpy started(m_c.get(), &AnimationController::turnStarted);
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        QCOMPARE(started.count(), 1);
        QCOMPARE(completed.count(), 1);
        QCOMPARE(m_c->state(), State::Idle);
        QCOMPARE(m_c->currentSpread(), single(1));
        QVERIFY(!m_c->beginDrag(TurnDirection::Forward, GrabCorner::Bottom, QPointF(1, 1)));
        m_c->setCurrentSpread(single(kPages - 1));
        QVERIFY(!m_c->requestTurn(TurnDirection::Forward));
        QCOMPARE(completed.count(), 1);
    }

    void enablingInstantFinishesRunningTurn()
    {
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        m_c->advance(100);
        m_c->setInstant(true);
        QCOMPARE(m_c->state(), State::Idle);
        QCOMPARE(completed.count(), 1);
        QCOMPARE(m_c->currentSpread(), single(1));
    }

    void setCurrentSpreadAborts()
    {
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        QSignalSpy cancelled(m_c.get(), &AnimationController::turnCancelled);
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        m_c->requestTurn(TurnDirection::Forward);
        m_c->advance(100);
        m_c->setCurrentSpread(single(6));
        QCOMPARE(m_c->state(), State::Idle);
        QCOMPARE(m_c->queuedTurns(), 0);
        QCOMPARE(m_c->progress(), 0.0);
        m_c->advance(2000);
        QCOMPARE(completed.count(), 0);
        QCOMPARE(cancelled.count(), 0);
        QCOMPARE(m_c->currentSpread(), single(6));
    }

    void finishNowCompletesEverything()
    {
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        m_c->requestTurn(TurnDirection::Forward);
        m_c->requestTurn(TurnDirection::Forward);
        m_c->advance(50);
        m_c->finishNow();
        QCOMPARE(m_c->state(), State::Idle);
        QCOMPARE(completed.count(), 3);
        QCOMPARE(m_c->currentSpread(), single(3));

        // During a return, finishNow ends the return.
        QSignalSpy cancelled(m_c.get(), &AnimationController::turnCancelled);
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        m_c->advance(100);
        m_c->cancel();
        m_c->finishNow();
        QCOMPARE(m_c->state(), State::Idle);
        QCOMPARE(cancelled.count(), 1);
        QCOMPARE(m_c->currentSpread(), single(3));
    }

    void reentrantRequestFromCompletedSlot()
    {
        int completions = 0;
        connect(m_c.get(), &AnimationController::turnCompleted, this, [&] {
            ++completions;
            if (completions < 3)
                QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        });
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        runUntilIdle();
        QCOMPARE(completions, 3);
        QCOMPARE(m_c->currentSpread(), single(3));
        QCOMPARE(m_c->state(), State::Idle);
    }

    void reentrantSetCurrentSpreadFromCompletedSlot()
    {
        // The reader may jump from a completion slot; queued turns are dropped.
        connect(m_c.get(), &AnimationController::turnCompleted, this, [&] { m_c->setCurrentSpread(single(8)); });
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        runUntilIdle();
        QCOMPARE(m_c->state(), State::Idle);
        QCOMPARE(m_c->currentSpread(), single(8));
        QCOMPARE(m_c->queuedTurns(), 0);
    }

    void changeOfMindWhileReturning()
    {
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        m_c->advance(300);
        m_c->cancel();
        QCOMPARE(m_c->state(), State::Returning);
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        QCOMPARE(m_c->state(), State::Completing);
        runUntilIdle();
        QCOMPARE(completed.count(), 1);
        QCOMPARE(m_c->currentSpread(), single(1));
    }

    void frameRequestedOnVisualChanges()
    {
        QSignalSpy frames(m_c.get(), &AnimationController::frameRequested);
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        const int before = frames.count();
        m_c->advance(16);
        QVERIFY(frames.count() > before);
    }

    void settersClamp()
    {
        m_c->setSpeed(100);
        QCOMPARE(m_c->speed(), 3.0);
        m_c->setSpeed(0.01);
        QCOMPARE(m_c->speed(), 0.25);
        QCOMPARE(m_c->turnDurationMs(), 2600);
        m_c->setTurnThreshold(0.0);
        QCOMPARE(m_c->turnThreshold(), 0.1);
        m_c->setTurnThreshold(5.0);
        QCOMPARE(m_c->turnThreshold(), 0.9);
    }

    void realClockAnimates()
    {
        m_c->setManualClock(false);
        QSignalSpy completed(m_c.get(), &AnimationController::turnCompleted);
        m_c->setSpeed(3.0);
        QVERIFY(m_c->requestTurn(TurnDirection::Forward));
        QVERIFY(completed.wait(3000));
        QCOMPARE(m_c->currentSpread(), single(1));
    }
};

QTEST_GUILESS_MAIN(TestAnimationController)
#include "tst_animationcontroller.moc"
