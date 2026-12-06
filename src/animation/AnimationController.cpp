#include "animation/AnimationController.h"

#include "animation/PageCurlEngine.h"
#include "core/Logger.h"

#include <algorithm>
#include <cmath>

namespace flipx {

namespace {
constexpr int kTickIntervalMs = 8;      // ~120 Hz; the scene graph coalesces to vsync
constexpr qreal kMaxTickMs = 100.0;     // clamp after stalls so the page does not teleport
constexpr qreal kRushPerQueued = 0.75;  // time-scale increase per queued request
constexpr qreal kQueuedTurnRush = 1.6;  // base time scale of turns started from the queue
constexpr qreal kMaxTimeScale = 3.5;
constexpr qreal kMinLineFraction = 0.18; // shortest release animation, fraction of a full turn
constexpr qreal kMinPathFraction = 0.3;  // shortest programmatic resume/reversal

inline qreal lerp(qreal a, qreal b, qreal t) { return a + (b - a) * t; }
} // namespace

AnimationController::AnimationController(QObject* parent)
    : QObject(parent)
{
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.setInterval(kTickIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, &AnimationController::onTick);
}

AnimationController::~AnimationController() = default;

// =========================================================================
// Configuration
// =========================================================================

void AnimationController::setSpreadResolver(SpreadResolver resolver)
{
    m_resolver = std::move(resolver);
}

void AnimationController::setPageAspect(qreal heightOverWidth)
{
    if (!std::isfinite(heightOverWidth) || heightOverWidth <= 0)
        return;
    m_aspect = std::clamp<qreal>(heightOverWidth, 0.05, 20.0);
}

void AnimationController::setInstant(bool instant)
{
    if (m_instant == instant)
        return;
    m_instant = instant;
    if (instant && isBusy())
        finishNow();
    emit instantChanged();
}

void AnimationController::setSpeed(qreal speed)
{
    if (!std::isfinite(speed))
        return;
    speed = std::clamp<qreal>(speed, 0.25, 3.0);
    if (qFuzzyCompare(speed, m_speed))
        return;
    m_speed = speed;
    emit speedChanged();
}

void AnimationController::setTurnThreshold(qreal threshold)
{
    if (!std::isfinite(threshold))
        return;
    threshold = std::clamp<qreal>(threshold, 0.1, 0.9);
    if (qFuzzyCompare(threshold, m_threshold))
        return;
    m_threshold = threshold;
    emit turnThresholdChanged();
}

int AnimationController::turnDurationMs() const
{
    return int(std::lround(kBaseDurationMs / m_speed));
}

// =========================================================================
// Spreads
// =========================================================================

std::optional<Spread> AnimationController::resolve(const Spread& from, TurnDirection direction) const
{
    if (!m_resolver)
        return std::nullopt;
    std::optional<Spread> to = m_resolver(from, direction);
    if (to && (to->isEmpty() || *to == from))
        return std::nullopt;
    return to;
}

void AnimationController::setCurrentSpread(const Spread& spread)
{
    const bool wasBusy = isBusy();
    if (wasBusy)
        abort();
    if (m_current == spread && !wasBusy)
        return;
    m_current = spread;
    emit frameRequested();
}

bool AnimationController::canTurn(TurnDirection direction) const
{
    return neighbor(direction).has_value();
}

std::optional<Spread> AnimationController::neighbor(TurnDirection direction) const
{
    return resolve(m_current, direction);
}

qreal AnimationController::modelProgress() const
{
    return modelFromProgress(m_progress);
}

qreal AnimationController::modelFromProgress(qreal progress) const
{
    return m_direction == TurnDirection::Forward ? progress : 1.0 - progress;
}

// =========================================================================
// Model-space helpers (normalized: x in [-1,1], y in [0,1])
// =========================================================================

qreal AnimationController::cornerY() const
{
    switch (m_corner) {
    case GrabCorner::Top: return 0.0;
    case GrabCorner::Bottom: return 1.0;
    case GrabCorner::Edge: break;
    }
    return m_edgeY;
}

QPointF AnimationController::restPointNormalized() const
{
    return {1.0, cornerY()};
}

QPointF AnimationController::turnedPointNormalized() const
{
    return {-1.0, cornerY()};
}

QPointF AnimationController::constrainNormalized(QPointF p) const
{
    // The engine works in pixels; a 1 x aspect page is the normalized space
    // with y scaled by the aspect so the spine constraint is isotropic.
    PageCurlEngine engine;
    engine.setPageSize(QSizeF(1.0, m_aspect));
    const QPointF c = engine.constrain(QPointF(p.x(), p.y() * m_aspect), m_corner, m_edgeY * m_aspect);
    return {c.x(), c.y() / m_aspect};
}

QPointF AnimationController::pathPointNormalized(qreal modelProgress) const
{
    PageCurlEngine engine;
    engine.setPageSize(QSizeF(1.0, m_aspect));
    const QPointF p = engine.pathPoint(modelProgress, m_corner, m_edgeY * m_aspect);
    return {p.x(), p.y() / m_aspect};
}

qreal AnimationController::progressFromCurl(QPointF curl) const
{
    const qreal model = std::clamp((1.0 - curl.x()) / 2.0, qreal(0), qreal(1));
    return m_direction == TurnDirection::Forward ? model : 1.0 - model;
}

qreal AnimationController::ease(Easing easing, qreal t)
{
    t = std::clamp<qreal>(t, 0, 1);
    switch (easing) {
    case Easing::InOut:
        // Cubic ease-in-out: the page lifts gently, sweeps, and settles.
        return t < 0.5 ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3) / 2;
    case Easing::Out:
        // Cubic ease-out: continues the motion of a released page and settles.
        return 1 - std::pow(1 - t, 3);
    }
    return t;
}

// =========================================================================
// State helpers
// =========================================================================

void AnimationController::setState(State s)
{
    if (m_state == s)
        return;
    m_state = s;
    emit stateChanged();
}

void AnimationController::setProgressInternal(qreal p)
{
    p = std::clamp<qreal>(p, 0, 1);
    if (p == m_progress)
        return;
    m_progress = p;
    emit progressChanged();
}

void AnimationController::setQueued(int queued)
{
    if (m_queued == queued)
        return;
    m_queued = queued;
    emit queuedTurnsChanged();
}

void AnimationController::setDirectionInternal(TurnDirection direction)
{
    if (m_direction == direction)
        return;
    m_direction = direction;
    emit directionChanged();
}

void AnimationController::startTimer()
{
    if (m_manualClock || m_timer.isActive())
        return;
    m_clock.start();
    m_lastTickMs = 0;
    m_timer.start();
}

void AnimationController::stopTimer()
{
    m_timer.stop();
}

void AnimationController::resetToRest()
{
    stopTimer();
    m_target = Spread{};
    m_timeScale = 1.0;
    m_dragOffset = QPointF();
    m_curlPoint = QPointF(1.0, 1.0);
    // Become Idle before announcing progress 0, so observers never see a busy
    // turn jump back to 0 % (the finished frame is p = 1, then Idle).
    const bool progressMoved = m_progress != 0;
    m_progress = 0;
    setState(State::Idle);
    if (progressMoved)
        emit progressChanged();
}

// =========================================================================
// Turn lifecycle
// =========================================================================

bool AnimationController::startTurn(TurnDirection direction, GrabCorner corner, bool programmatic,
                                    const Spread& target, State state)
{
    stopTimer();
    setDirectionInternal(direction);
    m_corner = corner;
    m_programmatic = programmatic;
    m_target = target;
    m_animElapsed = 0;
    m_animDuration = 0;
    m_progress = 0;
    m_curlPoint = direction == TurnDirection::Forward ? restPointNormalized() : turnedPointNormalized();
    setState(state);
    emit progressChanged();
    const quint64 gen = ++m_generation;
    emit turnStarted(direction, m_current, m_target);
    return gen == m_generation && m_state == state;
}

bool AnimationController::startProgrammaticTurn(TurnDirection direction)
{
    const std::optional<Spread> to = resolve(m_current, direction);
    if (!to)
        return false;
    m_edgeY = 1.0;
    if (!startTurn(direction, GrabCorner::Bottom, true, *to, State::Completing))
        return true; // a slot took over; the request itself was accepted
    animatePathTo(State::Completing, 1.0, Easing::InOut);
    return true;
}

void AnimationController::startAnimation(State state, qreal toProgress, int durationMs)
{
    m_animFrom = m_curlPoint;
    m_animFromProgress = m_progress;
    m_animToProgress = std::clamp<qreal>(toProgress, 0, 1);
    m_animElapsed = 0;
    m_animDuration = std::max(1, durationMs);
    setState(state);
    startTimer();
    emit frameRequested();
}

void AnimationController::animatePathTo(State state, qreal toProgress, Easing easing)
{
    m_programmatic = true;
    m_easing = easing;
    const qreal remaining = std::abs(toProgress - m_progress);
    // A fresh turn takes the full duration; resuming or reversing from mid-way
    // takes time proportional to the distance left (with a floor so short
    // reversals still read as motion).
    const qreal fraction = remaining >= 0.999 ? 1.0 : std::max(kMinPathFraction, remaining);
    startAnimation(state, toProgress, int(std::lround(turnDurationMs() * fraction)));
}

void AnimationController::animateLineTo(State state, qreal toProgress, Easing easing)
{
    m_programmatic = false;
    m_easing = easing;
    const bool toModelEnd = modelFromProgress(toProgress) >= 0.5;
    m_animTo = toModelEnd ? turnedPointNormalized() : restPointNormalized();
    // Duration proportional to the remaining distance (a full turn spans 2
    // normalized units).
    const QPointF delta = m_animTo - m_curlPoint;
    const qreal distance = std::hypot(delta.x(), delta.y()) / 2.0;
    const qreal fraction = std::clamp(distance * 1.1, kMinLineFraction, 1.0);
    startAnimation(state, toProgress, int(std::lround(turnDurationMs() * fraction)));
}

void AnimationController::startReturn()
{
    setQueued(0);
    m_timeScale = 1.0;
    if (m_programmatic)
        animatePathTo(State::Returning, 0.0, Easing::InOut);
    else
        animateLineTo(State::Returning, 0.0, Easing::Out);
}

void AnimationController::onTick()
{
    const qint64 now = m_clock.elapsed();
    const qreal dt = std::clamp<qreal>(qreal(now - m_lastTickMs), 0, kMaxTickMs);
    m_lastTickMs = now;
    step(dt);
}

void AnimationController::step(qreal dtMs)
{
    if (m_state != State::Completing && m_state != State::Returning) {
        stopTimer();
        return;
    }
    if (!(dtMs >= 0))
        dtMs = 0;
    m_animElapsed += dtMs * m_timeScale;
    const qreal t = m_animDuration > 0 ? std::min<qreal>(1.0, m_animElapsed / m_animDuration) : 1.0;
    const qreal e = ease(m_easing, t);

    const quint64 gen = m_generation;
    const State state = m_state;
    if (m_programmatic) {
        const qreal p = t >= 1.0 ? m_animToProgress : lerp(m_animFromProgress, m_animToProgress, e);
        m_curlPoint = pathPointNormalized(modelFromProgress(p));
        setProgressInternal(p);
    } else {
        const QPointF c = t >= 1.0 ? m_animTo
                                   : QPointF(lerp(m_animFrom.x(), m_animTo.x(), e), lerp(m_animFrom.y(), m_animTo.y(), e));
        // The segment joins two feasible points of a convex set, so the
        // constraint only guards against rounding.
        m_curlPoint = constrainNormalized(c);
        setProgressInternal(t >= 1.0 ? m_animToProgress : progressFromCurl(m_curlPoint));
    }
    emit frameRequested();
    if (gen != m_generation || m_state != state)
        return; // a slot aborted or redirected the turn
    if (t < 1.0)
        return;
    if (m_state == State::Completing)
        completeTurn();
    else
        returnedToRest();
}

void AnimationController::completeTurn()
{
    const TurnDirection direction = m_direction;
    const Spread done = m_target;
    m_current = done;
    m_afterReturn.reset();
    resetToRest();
    const quint64 gen = ++m_generation;
    emit turnCompleted(direction, m_current);
    emit frameRequested();
    if (gen != m_generation || m_state != State::Idle)
        return; // a slot started something new (queue continues after it)
    if (m_queued <= 0)
        return;
    setQueued(m_queued - 1);
    if (!startProgrammaticTurn(direction)) {
        setQueued(0); // reached the end of the document
        return;
    }
    if (m_state == State::Completing)
        m_timeScale = std::min(kMaxTimeScale, kQueuedTurnRush + kRushPerQueued * m_queued);
}

void AnimationController::returnedToRest()
{
    const TurnDirection direction = m_direction;
    const std::optional<TurnDirection> next = m_afterReturn;
    m_afterReturn.reset();
    setQueued(0);
    resetToRest();
    const quint64 gen = ++m_generation;
    emit turnCancelled(direction);
    emit frameRequested();
    if (next && gen == m_generation && m_state == State::Idle)
        requestTurn(*next);
}

bool AnimationController::instantTurn(TurnDirection direction)
{
    const std::optional<Spread> to = resolve(m_current, direction);
    if (!to)
        return false;
    const Spread from = m_current;
    setDirectionInternal(direction);
    m_target = *to;
    quint64 gen = ++m_generation;
    emit turnStarted(direction, from, *to);
    if (gen != m_generation)
        return false;
    m_current = *to;
    m_target = Spread{};
    gen = ++m_generation;
    emit turnCompleted(direction, m_current);
    emit frameRequested();
    return gen == m_generation;
}

// =========================================================================
// Commands
// =========================================================================

bool AnimationController::requestTurn(flipx::turn::Direction direction)
{
    if (m_instant) {
        if (isBusy())
            finishNow();
        if (m_state != State::Idle)
            return false;
        if (!canTurn(direction))
            return false;
        instantTurn(direction);
        return true;
    }

    switch (m_state) {
    case State::Idle: {
        if (m_queued > 0 && direction != m_direction)
            setQueued(0); // re-entrant request against a pending queue
        const int pending = m_queued;
        if (!startProgrammaticTurn(direction))
            return false;
        if (m_state == State::Completing && pending > 0)
            m_timeScale = std::min(kMaxTimeScale, 1.0 + kRushPerQueued * pending);
        return true;
    }
    case State::Dragging:
        // The user holds the page; programmatic turns would fight the pointer.
        return false;
    case State::Completing: {
        if (direction != m_direction) {
            // Opposite request: the page returns to rest (turn cancelled).
            startReturn();
            return true;
        }
        // Same direction: queue, provided the document has that many spreads.
        std::optional<Spread> s = m_target;
        for (int i = 0; i <= m_queued && s; ++i)
            s = resolve(*s, direction);
        if (!s)
            return false;
        if (m_queued >= kMaxQueuedTurns) {
            // Absorbed: we are already rushing through the maximum backlog.
            qCDebug(lcAnim) << "turn queue full; request coalesced";
            return true;
        }
        setQueued(m_queued + 1);
        m_timeScale = std::min(kMaxTimeScale, std::max(m_timeScale, 1.0 + kRushPerQueued * m_queued));
        return true;
    }
    case State::Returning:
        if (direction == m_direction) {
            // Change of mind: turn the page after all.
            m_afterReturn.reset();
            if (m_programmatic)
                animatePathTo(State::Completing, 1.0, Easing::InOut);
            else
                animateLineTo(State::Completing, 1.0, Easing::Out);
            return true;
        }
        if (!canTurn(direction))
            return false;
        m_afterReturn = direction;
        return true;
    }
    return false;
}

bool AnimationController::beginDrag(TurnDirection direction, GrabCorner corner, QPointF point)
{
    if (m_instant || m_state != State::Idle)
        return false;
    if (!std::isfinite(point.x()) || !std::isfinite(point.y()))
        return false;
    const std::optional<Spread> to = resolve(m_current, direction);
    if (!to)
        return false;

    setQueued(0);
    m_afterReturn.reset();
    m_timeScale = 1.0;
    m_corner = corner;
    m_edgeY = corner == GrabCorner::Edge ? std::clamp<qreal>(point.y(), 0, 1) : (corner == GrabCorner::Top ? 0.0 : 1.0);
    if (!startTurn(direction, corner, false, *to, State::Dragging))
        return m_state == State::Dragging;

    // Corners follow the pointer exactly; an edge grabbed mid-page keeps its
    // offset so the page does not jump toward the pointer.
    const QPointF start = direction == TurnDirection::Forward ? restPointNormalized() : turnedPointNormalized();
    m_dragOffset = corner == GrabCorner::Edge ? start - point : QPointF();
    m_curlPoint = constrainNormalized(point + m_dragOffset);
    setProgressInternal(progressFromCurl(m_curlPoint));
    emit frameRequested();
    return true;
}

void AnimationController::updateDrag(QPointF point)
{
    if (m_state != State::Dragging)
        return;
    if (!std::isfinite(point.x()) || !std::isfinite(point.y()))
        return;
    m_curlPoint = constrainNormalized(point + m_dragOffset);
    setProgressInternal(progressFromCurl(m_curlPoint));
    emit frameRequested();
}

void AnimationController::endDrag(qreal velocityX)
{
    if (m_state != State::Dragging)
        return;
    if (!std::isfinite(velocityX))
        velocityX = 0;
    // Velocity in the turning direction: forward turns move toward -x.
    const qreal toward = m_direction == TurnDirection::Forward ? -velocityX : velocityX;
    const bool flingTurn = toward >= kFlingVelocity;
    const bool flingBack = toward <= -kFlingVelocity;
    const bool complete = flingTurn || (!flingBack && m_progress >= m_threshold);
    if (complete)
        animateLineTo(State::Completing, 1.0, Easing::Out);
    else
        animateLineTo(State::Returning, 0.0, Easing::Out);
}

void AnimationController::cancel()
{
    switch (m_state) {
    case State::Idle:
    case State::Returning:
        return;
    case State::Dragging:
    case State::Completing:
        m_afterReturn.reset();
        startReturn();
        return;
    }
}

void AnimationController::abort()
{
    m_afterReturn.reset();
    setQueued(0);
    const bool wasBusy = isBusy();
    resetToRest();
    ++m_generation;
    if (wasBusy)
        emit frameRequested();
}

void AnimationController::finishNow()
{
    switch (m_state) {
    case State::Idle:
        return;
    case State::Returning:
        m_afterReturn.reset();
        setProgressInternal(0);
        returnedToRest();
        return;
    case State::Dragging:
    case State::Completing:
        break;
    }
    const TurnDirection direction = m_direction;
    int remaining = m_queued;
    setQueued(0);
    m_curlPoint = direction == TurnDirection::Forward ? turnedPointNormalized() : restPointNormalized();
    setProgressInternal(1.0);
    completeTurn();
    while (remaining-- > 0 && m_state == State::Idle) {
        if (!instantTurn(direction))
            break;
    }
}

// =========================================================================
// Clock
// =========================================================================

void AnimationController::setManualClock(bool manual)
{
    if (m_manualClock == manual)
        return;
    m_manualClock = manual;
    if (manual)
        stopTimer();
    else if (m_state == State::Completing || m_state == State::Returning)
        startTimer();
}

void AnimationController::advance(int milliseconds)
{
    if (milliseconds <= 0)
        return;
    step(qreal(milliseconds));
}

} // namespace flipx
