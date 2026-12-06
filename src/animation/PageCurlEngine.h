#pragma once

#include "TurnTypes.h"

#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QVector3D>

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace flipx {

// ===========================================================================
// PageCurlEngine — the geometry of a turning page (pure math, no Qt Quick).
// ===========================================================================
//
// MODEL SPACE. Every turn is modelled as a *forward* turn of one page that is
// hinged at the spine:
//
//      x = -W ........ x = 0 (spine) ........ x = W (free edge)
//      y = 0 at the top, y = H at the bottom (pixels, y grows downward).
//
// The flat page occupies [0,W]x[0,H]. A fully turned page lies mirrored on
// [-W,0]x[0,H]. Backward turns are rendered as the same forward model played
// in reverse (see AnimationController), so only one geometry exists.
//
// CYLINDER CURL. The user drags the grabbed corner C0 to a point D. Let
//   u    = normalize(C0 - D)      (unit vector pointing toward the free edge)
//   dist = |C0 - D|
//   r    = curl radius (shrinks to 0 at progress 0 and 1, see radiusFor())
// The curl axis is the line perpendicular to u through the point
//   A = C0 - u * a,  where a = (dist + pi*r) / 2.
// For a flat-page point p, let d = dot(p - A, u) (signed distance past the axis):
//   d <= 0         : flat, unchanged              pos = p,                       z = 0,       n = (0,0,1)
//   0 < d < pi*r   : wrapped on the cylinder      theta = d/r
//                                                 pos = p - u*d + u*r*sin(theta), z = r(1-cos), n = (-u sin, cos)
//   d >= pi*r      : flat again, upside down      pos = p - u*d - u*(d - pi*r),  z = 2r,      n = (0,0,-1)
// With that choice of `a` the corner C0 (d = a) lands exactly on D once it has
// rolled past the cylinder, so the grabbed corner follows the pointer.
//
// SPINE CONSTRAINT. Paper cannot stretch: D is clamped so that its distance
// from the spine end nearest the grabbed corner is <= W and from the far
// spine end is <= sqrt(W^2 + H^2).
//
// PAINTER'S ORDER. z grows monotonically with d, so emitting triangles in
// ascending d draws every surface after the ones it covers. Qt Quick
// materials cannot enable depth testing, and GPU APIs preserve primitive
// order within a draw call, so this gives correct overlap on every RHI
// backend (D3D11/12, Vulkan, Metal, OpenGL) without a depth buffer.
// ===========================================================================

struct CurlState {
    bool curled = false;     // false => page is flat (nothing to deform)
    QPointF corner0;         // rest position of the grabbed point
    QPointF drag;            // constrained current position of that point
    QPointF axisPoint;       // A (see above)
    QPointF direction;       // u (unit)
    qreal radius = 0;        // r in pixels
    qreal progress = 0;      // 0..1, horizontal progress of the turn
};

// Interleaved vertex for the turning page (8 floats, matches pagecurl.vert).
struct CurlVertex {
    float x, y;        // item-space position (after deformation)
    float u, v;        // texture coordinate of the flat page (0..1)
    float nx, ny, nz;  // surface normal (nz < 0 => back side faces viewer)
    float curl;        // d / (pi*r): <0 flat front, 0..1 cylinder, >1 flat back
};

// Vertex for soft shadows (matches shadow.vert).
struct ShadowVertex {
    float x, y;
    float alpha; // 0..1 shadow opacity at this vertex
};

class PageCurlEngine {
public:
    PageCurlEngine() = default;

    void setPageSize(const QSizeF& size); // W x H in pixels
    QSizeF pageSize() const { return m_size; }

    // Maximum curl radius as a fraction of the page width (default 0.12).
    void setRadiusFactor(qreal factor);
    qreal radiusFactor() const { return m_radiusFactor; }

    // Rest position of the grabbed point. For Edge, edgeY is the y (pixels)
    // where the edge was grabbed (clamped to [0,H]).
    QPointF restPoint(GrabCorner corner, qreal edgeY = 0) const;
    // Position of the grabbed point once the page is fully turned.
    QPointF turnedPoint(GrabCorner corner, qreal edgeY = 0) const;

    // Applies the spine constraint (and keeps Edge grabs on a horizontal line).
    QPointF constrain(QPointF drag, GrabCorner corner, qreal edgeY = 0) const;

    // Horizontal progress of a drag point: (W - x) / 2W, clamped to [0,1].
    qreal progressFor(QPointF drag) const;

    // Point on the canonical programmatic path at `progress` — a gentle arc
    // that lifts the corner toward the page centre mid-turn, giving the
    // diagonal fold of a real page turn.
    QPointF pathPoint(qreal progress, GrabCorner corner, qreal edgeY = 0) const;

    // Curl radius for a progress value: radiusFactor*W*sin(pi*p)^0.6 so the
    // page is perfectly flat at both ends of the turn.
    qreal radiusFor(qreal progress) const;

    CurlState solve(QPointF drag, GrabCorner corner, qreal edgeY = 0) const;

    struct Deformed {
        QPointF pos;
        qreal z = 0;
        QVector3D normal{0, 0, 1};
        qreal curl = -1; // d / (pi*r)
    };
    Deformed deform(QPointF p, const CurlState& state) const;

    // Tessellates the page into cols x rows quads (cols,rows >= 1; reduced if
    // the vertices would not fit 16-bit indices), splits the triangles that
    // straddle the curl axis exactly on it, deforms every vertex and emits
    // triangles sorted back-to-front. `origin` offsets model space into item
    // space (the item position of model (0,0) i.e. the spine top).
    // Backward turns need no mirrored variant: they are the forward model
    // played in reverse (see AnimationController).
    void buildMesh(const CurlState& state, int cols, int rows, QPointF origin,
                   std::vector<CurlVertex>& vertices, std::vector<std::uint16_t>& indices) const;

    // Soft shadows for the current curl, in item space:
    //  * the shadow the lifted page casts onto the page being revealed, a
    //    strip just beyond the cylinder crest, clipped to `revealRect`;
    //  * the drop shadow of the turned-over flap onto whatever lies beneath,
    //    clipped to `bookRect`.
    void buildShadows(const CurlState& state, QPointF origin, const QRectF& revealRect,
                      const QRectF& bookRect, qreal strength,
                      std::vector<ShadowVertex>& vertices, std::vector<std::uint16_t>& indices) const;

    // The two halves of buildShadows(), each *appending* to the buffers, so a
    // renderer can put them in different layers: the fold shadow goes under
    // the whole turning page, the flap shadow between the page's flat front
    // part and its lifted part (so the flap also shades the page it lies on).
    void appendFoldShadow(const CurlState& state, QPointF origin, const QRectF& revealRect, qreal strength,
                          std::vector<ShadowVertex>& vertices, std::vector<std::uint16_t>& indices) const;
    void appendFlapShadow(const CurlState& state, QPointF origin, const QRectF& bookRect, qreal strength,
                          std::vector<ShadowVertex>& vertices, std::vector<std::uint16_t>& indices) const;

    // Number of leading indices of a buildMesh() result whose triangles lie
    // on the flat, unlifted front part (mean curl < 0). Triangles are sorted
    // by d, so this is a prefix; found by binary search.
    static std::size_t flatFrontIndexCount(const std::vector<CurlVertex>& vertices,
                                           const std::vector<std::uint16_t>& indices);

private:
    QSizeF m_size{1, 1};
    qreal m_radiusFactor = 0.12;

    // Scratch buffers reused by buildMesh() so steady-state frames do not
    // allocate. One engine must therefore not run buildMesh() concurrently
    // from several threads (each owner uses its own engine).
    mutable std::vector<float> m_scratchD;
    mutable std::vector<std::pair<float, std::uint32_t>> m_scratchTris;
    mutable std::vector<std::array<std::uint16_t, 3>> m_scratchTriangles;
};

} // namespace flipx
