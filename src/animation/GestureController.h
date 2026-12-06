#pragma once

#include "TurnTypes.h"

#include <QPointF>
#include <QRectF>

namespace flipx {

// Pure pointer-gesture classifier for the book view (no Qt Quick dependency,
// unit-testable). PageCurlItem feeds it item-space pointer events.
//
// Zones (double-page layout):
//   * Right page outer corners (cornerSize * page width square)  -> forward drag, Top/Bottom corner
//   * Left page outer corners                                    -> backward drag
//   * Rest of the right page (dragToTurn)                        -> forward drag, Edge
//   * Rest of the left page  (dragToTurn)                        -> backward drag, Edge
//   * A press/release that never exceeded dragStartDistance      -> click (right=forward, left=backward)
// Single-page layout uses the right/left half of the single page instead of
// the right/left page; corners are the page's own right/left corners.
//
// A drag only starts once the pointer moved more than dragStartDistance
// *and* the horizontal movement points toward the spine (leftward for
// forward, rightward for backward) — vertical scrolls and outward drags are
// never hijacked.
class GestureController {
public:
    enum class Intent { None, ClickForward, ClickBackward, DragForward, DragBackward };

    struct Config {
        bool dragToTurn = true;
        bool cornerInteraction = true;
        qreal cornerSize = 0.18;        // fraction of page width
        qreal dragStartDistance = 6.0;  // px
        qreal clickMaxDurationMs = 500; // longer presses are not clicks
    };

    void setConfig(const Config& config) { m_config = config; }
    const Config& config() const { return m_config; }

    // Page rectangles in item space. Single page: pass the page as `right`
    // and an empty `left`, with doublePage = false.
    void setLayout(const QRectF& left, const QRectF& right, bool doublePage);

    // Returns true if the press landed on a page and is being tracked.
    bool press(QPointF pos, qint64 timeMs);
    // Returns DragForward/DragBackward exactly once, when a drag starts.
    Intent move(QPointF pos, qint64 timeMs);
    // Returns ClickForward/ClickBackward for clicks, None otherwise
    // (including the end of a drag — query wasDragging()).
    Intent release(QPointF pos, qint64 timeMs);
    void reset();

    bool isTracking() const { return m_tracking; }
    bool isDragging() const { return m_dragging; }
    bool wasDragging() const { return m_wasDragging; }
    TurnDirection dragDirection() const { return m_direction; }
    GrabCorner grabCorner() const { return m_corner; }
    // y of the grab point relative to the page (0 top .. 1 bottom).
    qreal grabY() const { return m_grabY; }
    // Pointer velocity in px/s (smoothed over the last ~80 ms).
    QPointF velocity() const { return m_velocity; }

    // Corner under the pointer for hover hints, if corner interaction applies.
    // Returns true and sets direction/corner when hovering a grabbable corner.
    bool hitCorner(QPointF pos, TurnDirection* direction, GrabCorner* corner) const;

private:
    enum class Side { None, Left, Right };
    Side sideAt(QPointF pos) const;
    QRectF pageRectFor(Side side) const;
    // Outer corner square of `side` containing pos, if any.
    bool cornerAt(Side side, QPointF pos, GrabCorner* corner) const;
    void addVelocitySample(QPointF pos, qint64 timeMs);

    Config m_config;
    QRectF m_left;
    QRectF m_right;
    bool m_double = true;

    bool m_tracking = false;
    bool m_dragging = false;
    bool m_wasDragging = false;
    bool m_rejected = false; // moved past the threshold in a non-turning direction
    bool m_canDrag = false;  // the press landed where a drag may start
    Side m_pressSide = Side::None;
    QPointF m_pressPos;
    qint64 m_pressTime = 0;
    QPointF m_lastPos;
    qint64 m_lastTime = 0;
    QPointF m_velocity;
    bool m_velocityValid = false;
    TurnDirection m_direction = TurnDirection::Forward;
    GrabCorner m_corner = GrabCorner::Edge;
    qreal m_grabY = 0.5;
};

} // namespace flipx
