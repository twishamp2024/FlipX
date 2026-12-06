#include "animation/GestureController.h"

#include <algorithm>
#include <cmath>

namespace flipx {

namespace {
// Velocity smoothing time constant: samples older than ~80 ms have little
// weight, so a flick is measured by its last few events.
constexpr qreal kVelocityWindowMs = 80.0;
// A drag must be mostly horizontal to start: |dx| >= ratio * |dy|.
// Corner grabs may be pulled diagonally; edge grabs must be clearly sideways
// so vertical scrolling over the page is never hijacked.
constexpr qreal kCornerHorizontalRatio = 0.2;
constexpr qreal kEdgeHorizontalRatio = 0.75;
} // namespace

void GestureController::setLayout(const QRectF& left, const QRectF& right, bool doublePage)
{
    m_left = left;
    m_right = right;
    m_double = doublePage;
}

GestureController::Side GestureController::sideAt(QPointF pos) const
{
    if (m_double) {
        if (!m_right.isEmpty() && m_right.contains(pos))
            return Side::Right;
        if (!m_left.isEmpty() && m_left.contains(pos))
            return Side::Left;
        return Side::None;
    }
    if (m_right.isEmpty() || !m_right.contains(pos))
        return Side::None;
    return pos.x() >= m_right.center().x() ? Side::Right : Side::Left;
}

QRectF GestureController::pageRectFor(Side side) const
{
    if (!m_double)
        return m_right;
    switch (side) {
    case Side::Left: return m_left;
    case Side::Right: return m_right;
    case Side::None: break;
    }
    return {};
}

bool GestureController::cornerAt(Side side, QPointF pos, GrabCorner* corner) const
{
    if (!m_config.cornerInteraction || side == Side::None)
        return false;
    const QRectF page = pageRectFor(side);
    if (page.isEmpty() || !page.contains(pos))
        return false;
    const qreal cs = std::max<qreal>(m_config.cornerSize, 0) * page.width();
    if (cs <= 0)
        return false;
    const bool horizontal = side == Side::Right ? pos.x() >= page.right() - cs : pos.x() <= page.left() + cs;
    if (!horizontal)
        return false;
    if (pos.y() <= page.top() + cs) {
        if (corner)
            *corner = GrabCorner::Top;
        return true;
    }
    if (pos.y() >= page.bottom() - cs) {
        if (corner)
            *corner = GrabCorner::Bottom;
        return true;
    }
    return false;
}

bool GestureController::press(QPointF pos, qint64 timeMs)
{
    reset();
    const Side side = sideAt(pos);
    if (side == Side::None)
        return false;

    m_tracking = true;
    m_pressSide = side;
    m_pressPos = pos;
    m_pressTime = timeMs;
    m_lastPos = pos;
    m_lastTime = timeMs;
    m_direction = side == Side::Right ? TurnDirection::Forward : TurnDirection::Backward;

    const QRectF page = pageRectFor(side);
    m_grabY = page.height() > 0 ? std::clamp((pos.y() - page.top()) / page.height(), qreal(0), qreal(1)) : 0.5;

    GrabCorner corner = GrabCorner::Edge;
    if (cornerAt(side, pos, &corner)) {
        m_corner = corner;
        m_canDrag = true;
    } else {
        m_corner = GrabCorner::Edge;
        m_canDrag = m_config.dragToTurn;
    }
    return true;
}

void GestureController::addVelocitySample(QPointF pos, qint64 timeMs)
{
    const qint64 dt = timeMs - m_lastTime;
    if (dt <= 0) {
        // Same timestamp (coalesced events): wait for a sample with a usable
        // time base; the displacement is carried into it.
        return;
    }
    const QPointF instant = (pos - m_lastPos) * (1000.0 / qreal(dt));
    if (!m_velocityValid) {
        m_velocity = instant;
        m_velocityValid = true;
    } else {
        // Exponential smoothing with a time constant, so irregular event
        // rates give the same effective averaging window.
        const qreal alpha = 1.0 - std::exp(-qreal(dt) / kVelocityWindowMs);
        m_velocity += (instant - m_velocity) * alpha;
    }
    m_lastPos = pos;
    m_lastTime = timeMs;
}

GestureController::Intent GestureController::move(QPointF pos, qint64 timeMs)
{
    if (!m_tracking)
        return Intent::None;
    addVelocitySample(pos, timeMs);
    if (m_dragging || m_rejected)
        return Intent::None;

    const QPointF delta = pos - m_pressPos;
    if (std::hypot(delta.x(), delta.y()) <= m_config.dragStartDistance)
        return Intent::None;

    // Movement toward the spine: leftward for forward, rightward for backward.
    const qreal toward = m_direction == TurnDirection::Forward ? -delta.x() : delta.x();
    const qreal ratio = m_corner == GrabCorner::Edge ? kEdgeHorizontalRatio : kCornerHorizontalRatio;
    const bool allowed = m_canDrag && toward > 0 && toward >= ratio * std::abs(delta.y());
    if (!allowed) {
        // Outward drag, vertical scroll or drag disabled: neither a turn nor
        // a click any more.
        m_rejected = true;
        return Intent::None;
    }
    m_dragging = true;
    return m_direction == TurnDirection::Forward ? Intent::DragForward : Intent::DragBackward;
}

GestureController::Intent GestureController::release(QPointF pos, qint64 timeMs)
{
    if (!m_tracking)
        return Intent::None;
    addVelocitySample(pos, timeMs);

    Intent result = Intent::None;
    if (m_dragging) {
        m_wasDragging = true;
    } else if (!m_rejected) {
        const QPointF delta = pos - m_pressPos;
        const bool still = std::hypot(delta.x(), delta.y()) <= m_config.dragStartDistance;
        const bool quick = qreal(timeMs - m_pressTime) <= m_config.clickMaxDurationMs;
        if (still && quick)
            result = m_pressSide == Side::Right ? Intent::ClickForward : Intent::ClickBackward;
    }
    m_tracking = false;
    m_dragging = false;
    return result;
}

void GestureController::reset()
{
    m_tracking = false;
    m_dragging = false;
    m_wasDragging = false;
    m_rejected = false;
    m_canDrag = false;
    m_pressSide = Side::None;
    m_velocity = QPointF();
    m_velocityValid = false;
}

bool GestureController::hitCorner(QPointF pos, TurnDirection* direction, GrabCorner* corner) const
{
    const Side side = sideAt(pos);
    GrabCorner c = GrabCorner::Edge;
    if (!cornerAt(side, pos, &c))
        return false;
    if (direction)
        *direction = side == Side::Right ? TurnDirection::Forward : TurnDirection::Backward;
    if (corner)
        *corner = c;
    return true;
}

} // namespace flipx
