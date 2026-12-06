#pragma once

#include "TurnTypes.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointF>
#include <QTimer>

#include <functional>
#include <optional>

namespace flipx {

// ===========================================================================
// AnimationController — the page-turn state machine.
// ===========================================================================
// Owns *what* is turning and *how far*; PageCurlItem decides how it looks.
//
// States
//   Idle       nothing moving; currentSpread() is displayed.
//   Dragging   the user holds the page; curlPoint follows the pointer.
//   Completing animating toward the fully turned position.
//   Returning  animating back to rest (turn cancelled).
//
// Model progress. Every turn is rendered as a forward turn (see
// PageCurlEngine). modelProgress() is the progress of that forward model:
//   Forward turn : modelProgress == progress()        (0 -> 1)
//   Backward turn: modelProgress == 1 - progress()    (1 -> 0)
// progress() is always "how much of the requested turn is done", 0..1:
//   p = 0.0 original spread fully visible, p = 0.5 half way, p = 1.0 done.
//
// Curl point. curlPoint() is the grabbed point in *normalized model space*:
// x in [-1, 1] (spine at 0, free edge at +1), y in [0, 1] (top to bottom).
// PageCurlItem scales it by the page size and runs PageCurlEngine on it.
// For programmatic turns the controller follows PageCurlEngine's canonical
// path (computed with the page aspect given by setPageAspect()).
//
// Rapid navigation. requestTurn() while a turn in the same direction is in
// flight queues it (max 3 pending) and speeds the current turn up; when the
// turn completes the next one starts immediately. A request in the opposite
// direction while completing reverses the current turn (it returns to rest
// and emits turnCancelled), clearing the queue. Only one page ever moves at
// a time.
//
// Instant mode (setInstant(true), or no GPU curl support): requestTurn()
// emits turnStarted and turnCompleted synchronously, without animation.
//
// The spread resolver is supplied by the reader: given a spread and a
// direction it returns the destination spread, or nullopt at the ends.
// ===========================================================================
class AnimationController : public QObject {
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ isBusy NOTIFY stateChanged)
    Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(flipx::turn::Direction direction READ direction NOTIFY directionChanged)
    Q_PROPERTY(bool instant READ instant WRITE setInstant NOTIFY instantChanged)
    Q_PROPERTY(qreal speed READ speed WRITE setSpeed NOTIFY speedChanged)
    Q_PROPERTY(qreal turnThreshold READ turnThreshold WRITE setTurnThreshold NOTIFY turnThresholdChanged)
    Q_PROPERTY(int queuedTurns READ queuedTurns NOTIFY queuedTurnsChanged)

public:
    enum class State { Idle, Dragging, Completing, Returning };
    Q_ENUM(State)

    using SpreadResolver = std::function<std::optional<Spread>(const Spread& from, TurnDirection direction)>;

    static constexpr int kBaseDurationMs = 650;  // full turn at speed 1.0
    static constexpr int kMaxQueuedTurns = 3;
    static constexpr qreal kFlingVelocity = 1.2; // normalized model x per second

    explicit AnimationController(QObject* parent = nullptr);
    ~AnimationController() override;

    // ---- configuration ----
    void setSpreadResolver(SpreadResolver resolver);
    void setPageAspect(qreal heightOverWidth); // for the programmatic path
    bool instant() const { return m_instant; }
    void setInstant(bool instant);
    qreal speed() const { return m_speed; }
    void setSpeed(qreal speed);               // 0.25..3.0
    qreal turnThreshold() const { return m_threshold; }
    void setTurnThreshold(qreal threshold);   // 0.1..0.9
    int turnDurationMs() const;                // kBaseDurationMs / speed

    // ---- spreads ----
    // Sets the displayed spread. While a turn is in progress this aborts it
    // (no completion signal) — the reader calls it for jumps (goToPage etc.).
    void setCurrentSpread(const Spread& spread);
    Spread currentSpread() const { return m_current; }
    Spread targetSpread() const { return m_target; } // valid while busy
    bool canTurn(TurnDirection direction) const;
    // Spread adjacent to the current one (used by the item to pre-render the
    // pages a turn will need before the user starts it).
    std::optional<Spread> neighbor(TurnDirection direction) const;

    // ---- state ----
    State state() const { return m_state; }
    bool isBusy() const { return m_state != State::Idle; }
    qreal progress() const { return m_progress; }
    qreal modelProgress() const;
    TurnDirection direction() const { return m_direction; }
    GrabCorner corner() const { return m_corner; }
    QPointF curlPoint() const { return m_curlPoint; } // normalized model space
    int queuedTurns() const { return m_queued; }

    // ---- commands ----
    // Programmatic turn (keys, buttons, clicks). Returns false at document ends.
    Q_INVOKABLE bool requestTurn(flipx::turn::Direction direction);
    // Pointer-driven turn. `point` is the pointer in normalized model space.
    // Returns false (and stays Idle) if the turn is impossible or busy.
    bool beginDrag(TurnDirection direction, GrabCorner corner, QPointF point);
    void updateDrag(QPointF point);
    // Release. velocityX is the pointer's model-x velocity (normalized units/s,
    // negative = toward the spine for forward turns). Completes when progress
    // >= threshold or the fling is fast enough in the turning direction.
    void endDrag(qreal velocityX);
    // Animate back to rest (if anything is moving).
    Q_INVOKABLE void cancel();
    // Stop immediately without completing; back to Idle, queue cleared.
    void abort();
    // Jump to the end of the current turn and of every queued turn.
    Q_INVOKABLE void finishNow();

    // ---- clock ----
    // Manual clock for deterministic tests: frames only advance via advance().
    void setManualClock(bool manual);
    void advance(int milliseconds);

signals:
    void stateChanged();
    void progressChanged();
    void directionChanged();
    void instantChanged();
    void speedChanged();
    void turnThresholdChanged();
    void queuedTurnsChanged();

    void turnStarted(flipx::turn::Direction direction, const flipx::Spread& from, const flipx::Spread& to);
    void turnCompleted(flipx::turn::Direction direction, const flipx::Spread& current);
    void turnCancelled(flipx::turn::Direction direction);
    // Visual state changed (curl point / progress); repaint.
    void frameRequested();

private:
    enum class Easing { InOut, Out };

    // Enters `state` for a new turn toward `target` and emits turnStarted.
    // Returns false if a slot connected to turnStarted changed the state.
    bool startTurn(TurnDirection direction, GrabCorner corner, bool programmatic, const Spread& target,
                   State state);
    void startAnimation(State state, qreal toProgress, int durationMs);
    // Release/return animation along a straight line in model space.
    void animateLineTo(State state, qreal toProgress, Easing easing);
    // Programmatic animation along the canonical path.
    void animatePathTo(State state, qreal toProgress, Easing easing);
    void startReturn();
    bool startProgrammaticTurn(TurnDirection direction);
    // Synchronous turn (instant mode / finishNow). False at the ends or if a
    // slot interfered.
    bool instantTurn(TurnDirection direction);
    void startTimer();
    void stopTimer();
    void onTick();
    void step(qreal dtMs);
    void setProgressInternal(qreal p);
    void setQueued(int queued);
    void setDirectionInternal(TurnDirection direction);
    void completeTurn();
    void returnedToRest();
    void setState(State s);
    void resetToRest();
    std::optional<Spread> resolve(const Spread& from, TurnDirection direction) const;
    qreal modelFromProgress(qreal progress) const;
    qreal progressFromCurl(QPointF curl) const;
    qreal cornerY() const;
    QPointF restPointNormalized() const;   // forward-model rest point of the grabbed point
    QPointF turnedPointNormalized() const; // forward-model turned point
    QPointF constrainNormalized(QPointF p) const;
    QPointF pathPointNormalized(qreal modelProgress) const;
    static qreal ease(Easing easing, qreal t);

    SpreadResolver m_resolver;
    Spread m_current;
    Spread m_target;
    State m_state = State::Idle;
    TurnDirection m_direction = TurnDirection::Forward;
    GrabCorner m_corner = GrabCorner::Bottom;
    qreal m_edgeY = 1.0;           // normalized y for Edge grabs
    QPointF m_curlPoint{1.0, 1.0};
    qreal m_progress = 0;
    bool m_programmatic = true;    // follow canonical path vs. interpolate from drag
    QPointF m_animFrom;            // curl point where the animation started
    qreal m_animFromProgress = 0;
    qreal m_animToProgress = 0;
    qreal m_animElapsed = 0;
    qreal m_animDuration = 0;
    int m_queued = 0;
    qreal m_aspect = 1.414;
    bool m_instant = false;
    qreal m_speed = 1.0;
    qreal m_threshold = 0.35;
    bool m_manualClock = false;
    QTimer m_timer;
    QElapsedTimer m_clock;
    qint64 m_lastTickMs = 0;

    QPointF m_animTo;              // curl point where a line animation ends
    Easing m_easing = Easing::InOut;
    QPointF m_dragOffset;          // grab offset kept during Edge drags
    qreal m_timeScale = 1.0;       // > 1 while rapid-navigation requests are queued
    quint64 m_generation = 0;      // bumped on every turn start/end/abort (re-entrancy guard)
    std::optional<TurnDirection> m_afterReturn; // turn to start once back at rest
};

} // namespace flipx
