#include "animation/PageCurlEngine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

namespace flipx {

namespace {

constexpr qreal kPi = std::numbers::pi_v<qreal>;
// Lift of the corner toward the page centre at mid-turn on the canonical
// path, as a fraction of the page height (capped relative to the width so
// landscape pages do not fold too steeply).
constexpr qreal kPathLift = 0.20;
constexpr qreal kPathLiftMaxOfWidth = 0.30;

inline qreal dot(QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); }
inline qreal norm(QPointF a) { return std::hypot(a.x(), a.y()); }
inline bool finite(QPointF p) { return std::isfinite(p.x()) && std::isfinite(p.y()); }

// Projects p onto the closed disc (centre c, radius rad).
QPointF projectToDisc(QPointF p, QPointF c, qreal rad)
{
    const QPointF d = p - c;
    const qreal len = norm(d);
    if (len <= rad || len <= 0)
        return p;
    return c + d * (rad / len);
}

inline bool inDisc(QPointF p, QPointF c, qreal rad, qreal eps) { return norm(p - c) <= rad + eps; }

// ---------------------------------------------------------------------------
// Convex polygon clipping (Sutherland-Hodgman) with an attribute that is an
// affine function of position (shadow alpha). Linear interpolation along a
// clipped edge reproduces an affine function exactly, so alpha stays correct
// at every new vertex. Fixed capacity: no heap traffic per frame.
// ---------------------------------------------------------------------------
struct SVert {
    QPointF p;
    qreal a = 0;
};

struct Poly {
    static constexpr int kCapacity = 32;
    std::array<SVert, kCapacity> v{};
    int n = 0;
    void add(QPointF p, qreal a)
    {
        if (n < kCapacity)
            v[std::size_t(n++)] = SVert{p, a};
    }
};

// Keeps the part of `in` where dist(p) >= 0; dist must be affine.
template<typename Dist>
void clipHalfPlane(const Poly& in, Poly& out, Dist dist)
{
    out.n = 0;
    if (in.n == 0)
        return;
    for (int i = 0; i < in.n; ++i) {
        const SVert& cur = in.v[std::size_t(i)];
        const SVert& nxt = in.v[std::size_t((i + 1) % in.n)];
        const qreal dc = dist(cur.p);
        const qreal dn = dist(nxt.p);
        if (dc >= 0)
            out.add(cur.p, cur.a);
        if ((dc >= 0) != (dn >= 0)) {
            const qreal t = dc / (dc - dn);
            out.add(cur.p + (nxt.p - cur.p) * t, cur.a + (nxt.a - cur.a) * t);
        }
    }
}

void clipToRect(Poly& poly, const QRectF& r)
{
    Poly tmp;
    clipHalfPlane(poly, tmp, [&](QPointF p) { return p.x() - r.left(); });
    clipHalfPlane(tmp, poly, [&](QPointF p) { return r.right() - p.x(); });
    clipHalfPlane(poly, tmp, [&](QPointF p) { return p.y() - r.top(); });
    clipHalfPlane(tmp, poly, [&](QPointF p) { return r.bottom() - p.y(); });
}

// Triangulates a convex polygon as a fan and appends it.
void emitPolygon(const Poly& poly, std::vector<ShadowVertex>& vertices, std::vector<std::uint16_t>& indices)
{
    if (poly.n < 3)
        return;
    const std::size_t base = vertices.size();
    if (base + std::size_t(poly.n) >= 65535)
        return; // index range exhausted; shadows are decoration, drop the rest
    for (int i = 0; i < poly.n; ++i) {
        const SVert& s = poly.v[std::size_t(i)];
        vertices.push_back({float(s.p.x()), float(s.p.y()), float(std::clamp<qreal>(s.a, 0, 1))});
    }
    for (int i = 1; i + 1 < poly.n; ++i) {
        indices.push_back(std::uint16_t(base));
        indices.push_back(std::uint16_t(base + std::size_t(i)));
        indices.push_back(std::uint16_t(base + std::size_t(i) + 1));
    }
}

void emitClipped(Poly& poly, const QRectF& clip, std::vector<ShadowVertex>& vertices,
                 std::vector<std::uint16_t>& indices)
{
    clipToRect(poly, clip);
    emitPolygon(poly, vertices, indices);
}

inline qreal smoothstep(qreal e0, qreal e1, qreal x)
{
    const qreal t = std::clamp((x - e0) / (e1 - e0), qreal(0), qreal(1));
    return t * t * (3 - 2 * t);
}

} // namespace

// ===========================================================================
// Configuration and the turn path
// ===========================================================================

void PageCurlEngine::setPageSize(const QSizeF& size)
{
    const qreal w = std::isfinite(size.width()) ? size.width() : 1.0;
    const qreal h = std::isfinite(size.height()) ? size.height() : 1.0;
    m_size = QSizeF(std::max<qreal>(w, 1e-3), std::max<qreal>(h, 1e-3));
}

void PageCurlEngine::setRadiusFactor(qreal factor)
{
    if (std::isfinite(factor))
        m_radiusFactor = std::clamp<qreal>(factor, 0.0, 0.5);
}

QPointF PageCurlEngine::restPoint(GrabCorner corner, qreal edgeY) const
{
    const qreal w = m_size.width();
    const qreal h = m_size.height();
    switch (corner) {
    case GrabCorner::Bottom: return {w, h};
    case GrabCorner::Top: return {w, 0};
    case GrabCorner::Edge: break;
    }
    return {w, std::isfinite(edgeY) ? std::clamp<qreal>(edgeY, 0, h) : h * 0.5};
}

QPointF PageCurlEngine::turnedPoint(GrabCorner corner, qreal edgeY) const
{
    const QPointF r = restPoint(corner, edgeY);
    return {-r.x(), r.y()};
}

QPointF PageCurlEngine::constrain(QPointF drag, GrabCorner corner, qreal edgeY) const
{
    const qreal w = m_size.width();
    const qreal h = m_size.height();
    if (!finite(drag))
        return restPoint(corner, edgeY);

    if (corner == GrabCorner::Edge) {
        // Vertical fold: the grabbed edge point slides along its own row and
        // cannot travel further than one page width from the spine.
        const qreal y = restPoint(corner, edgeY).y();
        return {std::clamp<qreal>(drag.x(), -w, w), y};
    }

    // A grabbed corner never leaves the page's vertical extent on its own
    // side (dragging the bottom corner below the book just keeps it flat).
    QPointF p = drag;
    if (corner == GrabCorner::Bottom)
        p.setY(std::min(p.y(), h));
    else
        p.setY(std::max(p.y(), qreal(0)));

    // Paper cannot stretch: the corner stays within W of the spine end on
    // its side and within the page diagonal of the far spine end. The
    // feasible set is the intersection of two discs; we return the exact
    // nearest feasible point.
    const QPointF nearC = corner == GrabCorner::Bottom ? QPointF(0, h) : QPointF(0, 0);
    const QPointF farC = corner == GrabCorner::Bottom ? QPointF(0, 0) : QPointF(0, h);
    const qreal nearR = w;
    const qreal farR = std::hypot(w, h);
    const qreal eps = 1e-9 * (w + h);

    if (inDisc(p, nearC, nearR, eps) && inDisc(p, farC, farR, eps))
        return p;
    const QPointF pn = projectToDisc(p, nearC, nearR);
    if (inDisc(pn, farC, farR, eps))
        return pn;
    const QPointF pf = projectToDisc(p, farC, farR);
    if (inDisc(pf, nearC, nearR, eps))
        return pf;
    // Both projections infeasible: the answer is one of the two circle
    // intersection points, which are exactly the rest and turned corners.
    const QPointF a(w, nearC.y());
    const QPointF b(-w, nearC.y());
    return norm(p - a) <= norm(p - b) ? a : b;
}

qreal PageCurlEngine::progressFor(QPointF drag) const
{
    const qreal w = m_size.width();
    if (!std::isfinite(drag.x()))
        return 0;
    return std::clamp((w - drag.x()) / (2 * w), qreal(0), qreal(1));
}

QPointF PageCurlEngine::pathPoint(qreal progress, GrabCorner corner, qreal edgeY) const
{
    const qreal w = m_size.width();
    const qreal h = m_size.height();
    const qreal p = std::isfinite(progress) ? std::clamp<qreal>(progress, 0, 1) : 0;
    // x is linear in progress so progressFor(pathPoint(p)) == p; y follows a
    // half sine so the corner rises toward the page centre mid-turn and comes
    // back down as the page lands, which tilts the fold like a real turn.
    const qreal x = w - 2 * w * p;
    const qreal lift = std::min(kPathLift * h, kPathLiftMaxOfWidth * w) * std::sin(kPi * p);
    QPointF pt;
    switch (corner) {
    case GrabCorner::Bottom: pt = {x, h - lift}; break;
    case GrabCorner::Top: pt = {x, lift}; break;
    case GrabCorner::Edge: pt = {x, restPoint(corner, edgeY).y()}; break;
    }
    return constrain(pt, corner, edgeY);
}

qreal PageCurlEngine::radiusFor(qreal progress) const
{
    const qreal p = std::isfinite(progress) ? std::clamp<qreal>(progress, 0, 1) : 0;
    const qreal s = std::max<qreal>(std::sin(kPi * p), 0);
    return m_radiusFactor * m_size.width() * std::pow(s, 0.6);
}

// ===========================================================================
// Cylinder curl
// ===========================================================================

CurlState PageCurlEngine::solve(QPointF drag, GrabCorner corner, qreal edgeY) const
{
    CurlState st;
    st.corner0 = restPoint(corner, edgeY);
    st.drag = constrain(drag, corner, edgeY);
    st.progress = progressFor(st.drag);
    st.radius = radiusFor(st.progress);

    const QPointF diff = st.corner0 - st.drag;
    const qreal dist = norm(diff);
    if (dist <= 1e-6 * m_size.width()) {
        // Nothing to deform: page lies flat at rest.
        st.curled = false;
        st.direction = QPointF(1, 0);
        st.axisPoint = st.corner0;
        st.radius = 0;
        return st;
    }
    st.curled = true;
    st.direction = diff / dist;
    // a = (dist + pi r) / 2 puts the corner (d = a) exactly on the drag point
    // once it has rolled past the cylinder (a >= pi r  <=>  dist >= pi r).
    const qreal a = (dist + kPi * st.radius) / 2;
    st.axisPoint = st.corner0 - st.direction * a;
    return st;
}

PageCurlEngine::Deformed PageCurlEngine::deform(QPointF p, const CurlState& state) const
{
    Deformed out;
    out.pos = p;
    if (!state.curled)
        return out;

    const QPointF u = state.direction;
    const qreal r = state.radius;
    const qreal d = dot(p - state.axisPoint, u);
    const qreal halfCirc = kPi * r;

    if (d <= 0) {
        // Flat front part, untouched.
        out.curl = halfCirc > 1e-9 ? std::max<qreal>(d / halfCirc, -4) : -4;
        return out;
    }
    if (d < halfCirc) {
        // Wrapped on the cylinder of radius r lying on the axis line.
        const qreal theta = d / r;
        const qreal s = std::sin(theta);
        const qreal c = std::cos(theta);
        out.pos = p - u * d + u * (r * s);
        out.z = r * (1 - c);
        out.normal = QVector3D(float(-u.x() * s), float(-u.y() * s), float(c));
        out.curl = d / halfCirc;
        return out;
    }
    // Past the cylinder: flat again, upside down, mirrored back over the page.
    out.pos = p - u * d - u * (d - halfCirc);
    out.z = 2 * r;
    out.normal = QVector3D(0, 0, -1);
    out.curl = halfCirc > 1e-9 ? std::min<qreal>(d / halfCirc, 4) : 4;
    return out;
}

// ===========================================================================
// Mesh
// ===========================================================================

void PageCurlEngine::buildMesh(const CurlState& state, int cols, int rows, QPointF origin,
                               std::vector<CurlVertex>& vertices, std::vector<std::uint16_t>& indices) const
{
    cols = std::clamp(cols, 1, 1024);
    rows = std::clamp(rows, 1, 1024);
    // Keep the vertex count addressable by 16-bit indices, including the
    // vertices added where triangles are split at the curl axis (a line
    // crosses at most cols + rows + 1 quads: two triangles, two new vertices
    // each).
    const auto maxSplitVertices = [](int c, int r) { return std::size_t(4) * std::size_t(c + r + 1); };
    while (std::size_t(cols + 1) * std::size_t(rows + 1) + maxSplitVertices(cols, rows) >= 65536) {
        cols = std::max(1, cols * 3 / 4);
        rows = std::max(1, rows * 3 / 4);
    }

    const qreal w = m_size.width();
    const qreal h = m_size.height();
    const int stride = cols + 1;
    const std::size_t gridVertices = std::size_t(stride) * std::size_t(rows + 1);
    const std::size_t gridTriangles = std::size_t(cols) * std::size_t(rows) * 2;

    // Capacity for the worst case, reserved once per mesh size: steady-state
    // frames never allocate even though the split count varies.
    vertices.reserve(gridVertices + maxSplitVertices(cols, rows));
    indices.reserve((gridTriangles + 2 * std::size_t(2 * (cols + rows + 1))) * 3);
    m_scratchTriangles.reserve(gridTriangles + 2 * std::size_t(2 * (cols + rows + 1)));
    m_scratchTris.reserve(m_scratchTriangles.capacity());
    m_scratchD.reserve(vertices.capacity());

    vertices.resize(gridVertices);
    m_scratchD.resize(gridVertices);

    const QPointF u = state.direction;
    auto makeVertex = [&](qreal fu, qreal fv, CurlVertex& v) -> float {
        const QPointF p(fu * w, fv * h);
        const Deformed def = deform(p, state);
        v.x = float(origin.x() + def.pos.x());
        v.y = float(origin.y() + def.pos.y());
        v.u = float(fu);
        v.v = float(fv);
        v.nx = def.normal.x();
        v.ny = def.normal.y();
        v.nz = def.normal.z();
        v.curl = float(def.curl);
        // Sort key: the signed distance past the axis (z is monotonic in it).
        // For a flat page any constant key is fine.
        return state.curled ? float(dot(p - state.axisPoint, u)) : 0.0f;
    };
    for (int j = 0; j <= rows; ++j) {
        const qreal fv = qreal(j) / rows;
        for (int i = 0; i <= cols; ++i) {
            const std::size_t k = std::size_t(j * stride + i);
            m_scratchD[k] = makeVertex(qreal(i) / cols, fv, vertices[k]);
        }
    }

    // Grid triangles.
    m_scratchTriangles.clear();
    for (int j = 0; j < rows; ++j) {
        for (int i = 0; i < cols; ++i) {
            const auto i00 = std::uint16_t(j * stride + i);
            const auto i10 = std::uint16_t(i00 + 1);
            const auto i01 = std::uint16_t(i00 + stride);
            const auto i11 = std::uint16_t(i01 + 1);
            m_scratchTriangles.push_back({i00, i10, i11});
            m_scratchTriangles.push_back({i00, i11, i01});
        }
    }

    // Split every triangle that straddles the axis (d = 0) exactly on it.
    // Otherwise a triangle that is partly flat and partly lifted is drawn
    // entirely in one layer, and its flat part pokes through the flap shadow
    // as an axis-aligned notch. d is affine in the flat page coordinates, so
    // the intersection is exact; the new vertices lie on the axis, where the
    // deformation is the identity.
    if (state.curled) {
        auto splitPoint = [&](std::uint16_t a, std::uint16_t b) -> std::uint16_t {
            const float da = m_scratchD[a];
            const float db = m_scratchD[b];
            const qreal t = std::clamp<qreal>(qreal(da) / qreal(da - db), 0.0, 1.0);
            const CurlVertex va = vertices[a];
            const CurlVertex vb = vertices[b];
            CurlVertex v{};
            const float d = makeVertex(va.u + (vb.u - va.u) * t, va.v + (vb.v - va.v) * t, v);
            vertices.push_back(v);
            m_scratchD.push_back(d);
            return std::uint16_t(vertices.size() - 1);
        };
        const std::size_t original = m_scratchTriangles.size();
        for (std::size_t t = 0; t < original; ++t) {
            const std::array<std::uint16_t, 3> tri = m_scratchTriangles[t];
            const float d0 = m_scratchD[tri[0]], d1 = m_scratchD[tri[1]], d2 = m_scratchD[tri[2]];
            const bool n0 = d0 < 0, n1 = d1 < 0, n2 = d2 < 0;
            const int negatives = int(n0) + int(n1) + int(n2);
            if (negatives == 0 || negatives == 3 || std::min({d0, d1, d2}) >= 0 || std::max({d0, d1, d2}) <= 0)
                continue;
            if (vertices.size() + 2 > 65535)
                break; // cannot happen with the grid cap above; keep the unsplit mesh
            // The vertex alone on its side, then the other two in winding order.
            int lone;
            if (negatives == 1)
                lone = n0 ? 0 : (n1 ? 1 : 2);
            else
                lone = !n0 ? 0 : (!n1 ? 1 : 2);
            const std::uint16_t s = tri[std::size_t(lone)];
            const std::uint16_t p = tri[std::size_t((lone + 1) % 3)];
            const std::uint16_t q = tri[std::size_t((lone + 2) % 3)];
            const std::uint16_t x = splitPoint(s, p);
            const std::uint16_t y = splitPoint(s, q);
            m_scratchTriangles[t] = {s, x, y};
            m_scratchTriangles.push_back({x, p, q});
            m_scratchTriangles.push_back({x, q, y});
        }
    }

    // Painter's order: ascending mean d == ascending height above the page.
    // The keys are nearly pre-sorted along rows; std::sort is ~0.1 ms for
    // the densest mesh and never allocates.
    const std::size_t triCount = m_scratchTriangles.size();
    m_scratchTris.resize(triCount);
    for (std::size_t t = 0; t < triCount; ++t) {
        const auto& tri = m_scratchTriangles[t];
        m_scratchTris[t] = {(m_scratchD[tri[0]] + m_scratchD[tri[1]] + m_scratchD[tri[2]]) * (1.0f / 3.0f),
                            std::uint32_t(t)};
    }
    std::sort(m_scratchTris.begin(), m_scratchTris.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });

    indices.resize(triCount * 3);
    std::size_t o = 0;
    for (const auto& key : m_scratchTris) {
        const auto& tri = m_scratchTriangles[key.second];
        indices[o++] = tri[0];
        indices[o++] = tri[1];
        indices[o++] = tri[2];
    }
}

std::size_t PageCurlEngine::flatFrontIndexCount(const std::vector<CurlVertex>& vertices,
                                                const std::vector<std::uint16_t>& indices)
{
    const std::size_t triCount = indices.size() / 3;
    auto meanCurl = [&](std::size_t tri) {
        const std::size_t b = tri * 3;
        const std::size_t a0 = indices[b], a1 = indices[b + 1], a2 = indices[b + 2];
        if (a0 >= vertices.size() || a1 >= vertices.size() || a2 >= vertices.size())
            return 1.0f;
        return (vertices[a0].curl + vertices[a1].curl + vertices[a2].curl) * (1.0f / 3.0f);
    };
    // First triangle whose mean curl is >= 0 (curl is d / (pi r), a positive
    // multiple of the sort key, so it is sorted too).
    std::size_t lo = 0, hi = triCount;
    while (lo < hi) {
        const std::size_t mid = lo + (hi - lo) / 2;
        if (meanCurl(mid) < 0.0f)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo * 3;
}

// ===========================================================================
// Shadows
// ===========================================================================

void PageCurlEngine::buildShadows(const CurlState& state, QPointF origin, const QRectF& revealRect,
                                  const QRectF& bookRect, qreal strength,
                                  std::vector<ShadowVertex>& vertices, std::vector<std::uint16_t>& indices) const
{
    vertices.clear();
    indices.clear();
    appendFoldShadow(state, origin, revealRect, strength, vertices, indices);
    appendFlapShadow(state, origin, bookRect, strength, vertices, indices);
}

// Fold shadow: the lifted page shades the page being revealed in a strip that
// starts just inside the cylinder's silhouette (s = r, the crest line seen from
// above; the strip's start is hidden under the cylinder so no seam shows) and
// fades out over a width that grows with the radius. The strip is split into
// bands whose alpha follows (1 - t)^2, giving a soft, non-linear falloff from
// piecewise-affine pieces. Each band is clipped to revealRect.
void PageCurlEngine::appendFoldShadow(const CurlState& state, QPointF origin, const QRectF& revealRect,
                                      qreal strength, std::vector<ShadowVertex>& vertices,
                                      std::vector<std::uint16_t>& indices) const
{
    if (!state.curled || strength <= 0 || revealRect.isEmpty())
        return;
    const qreal w = m_size.width();
    const qreal h = m_size.height();
    const qreal r = state.radius;
    const qreal rMax = std::max<qreal>(m_radiusFactor * w, 1e-6);
    // Fade in/out with the curl so a flat page casts nothing.
    const qreal alpha0 = std::clamp<qreal>(strength, 0, 1) * 0.42 * smoothstep(0.0, 0.45 * rMax, r);
    if (alpha0 <= 1e-4)
        return;

    const QPointF u = state.direction;
    const QPointF v(-u.y(), u.x());
    const QPointF a = origin + state.axisPoint;
    const qreal start = 0.7 * r;
    const qreal width = 0.55 * r + 0.035 * w + 4.0;
    const qreal along = 2.0 * (w + h); // long enough to cross the whole book

    constexpr int kBands = 5;
    for (int k = 0; k < kBands; ++k) {
        const qreal t0 = qreal(k) / kBands;
        const qreal t1 = qreal(k + 1) / kBands;
        const qreal s0 = start + width * t0;
        const qreal s1 = start + width * t1;
        const qreal a0 = alpha0 * (1 - t0) * (1 - t0);
        const qreal a1 = alpha0 * (1 - t1) * (1 - t1);
        Poly poly;
        poly.add(a + u * s0 - v * along, a0);
        poly.add(a + u * s1 - v * along, a1);
        poly.add(a + u * s1 + v * along, a1);
        poly.add(a + u * s0 + v * along, a0);
        emitClipped(poly, revealRect, vertices, indices);
    }
}

// Flap shadow: the part of the page that has rolled past the cylinder lies
// upside down at height z = 2r. Its footprint is the page rectangle clipped to
// d >= pi*r and reflected across the line d = pi*r/2 (that is what deform()
// does to it). The shadow is that convex polygon shifted away from a light at
// the upper left by an offset proportional to z, with a soft fringe: the
// polygon itself at full alpha, an outward band of width `blur` per edge
// fading to 0 and a small fan per corner. Every piece is convex with affine
// alpha, so each is clipped to bookRect exactly.
void PageCurlEngine::appendFlapShadow(const CurlState& state, QPointF origin, const QRectF& bookRect,
                                      qreal strength, std::vector<ShadowVertex>& vertices,
                                      std::vector<std::uint16_t>& indices) const
{
    if (!state.curled || strength <= 0 || bookRect.isEmpty())
        return;
    const qreal w = m_size.width();
    const qreal h = m_size.height();
    const qreal r = state.radius;
    const qreal rMax = std::max<qreal>(m_radiusFactor * w, 1e-6);
    const qreal alpha = std::clamp<qreal>(strength, 0, 1) * 0.30 * smoothstep(0.0, 0.35 * rMax, r);
    if (alpha <= 1e-4)
        return;

    const QPointF u = state.direction;
    const qreal halfCirc = kPi * r;
    const QPointF axis = state.axisPoint;

    // Page rectangle (model space) restricted to the flap: d >= pi*r.
    Poly page;
    page.add({0, 0}, alpha);
    page.add({w, 0}, alpha);
    page.add({w, h}, alpha);
    page.add({0, h}, alpha);
    Poly flap;
    clipHalfPlane(page, flap, [&](QPointF p) { return dot(p - axis, u) - halfCirc; });
    if (flap.n < 3)
        return;

    const qreal z = 2 * r;
    const QPointF offset = QPointF(0.10, 0.20) * z;
    const qreal blur = 3.0 + 0.55 * r;

    // Reflect into place and move to item space.
    Poly shadow;
    for (int i = 0; i < flap.n; ++i) {
        const QPointF p = flap.v[std::size_t(i)].p;
        const qreal d = dot(p - axis, u);
        shadow.add(origin + p - u * (2 * d - halfCirc) + offset, alpha);
    }
    // Orientation (reflection flips it): make outward normals point outward.
    qreal area2 = 0;
    for (int i = 0; i < shadow.n; ++i) {
        const QPointF p0 = shadow.v[std::size_t(i)].p;
        const QPointF p1 = shadow.v[std::size_t((i + 1) % shadow.n)].p;
        area2 += p0.x() * p1.y() - p1.x() * p0.y();
    }
    if (std::abs(area2) < 1e-9)
        return;
    const qreal orient = area2 > 0 ? 1.0 : -1.0;

    // Core.
    {
        Poly core = shadow;
        emitClipped(core, bookRect, vertices, indices);
    }
    // Edge outward normal for edge i (from vertex i to i+1).
    auto edgeNormal = [&](int i) {
        const QPointF p0 = shadow.v[std::size_t(i)].p;
        const QPointF p1 = shadow.v[std::size_t((i + 1) % shadow.n)].p;
        const QPointF e = p1 - p0;
        const qreal len = norm(e);
        if (len < 1e-9)
            return QPointF();
        // With y down, a positive signed area means clockwise on screen;
        // (e.y, -e.x) then points outward.
        return QPointF(e.y(), -e.x()) * (orient / len);
    };
    for (int i = 0; i < shadow.n; ++i) {
        const QPointF n = edgeNormal(i);
        if (n.isNull())
            continue;
        const QPointF p0 = shadow.v[std::size_t(i)].p;
        const QPointF p1 = shadow.v[std::size_t((i + 1) % shadow.n)].p;
        Poly band;
        band.add(p0, alpha);
        band.add(p1, alpha);
        band.add(p1 + n * blur, 0);
        band.add(p0 + n * blur, 0);
        emitClipped(band, bookRect, vertices, indices);
    }
    // Rounded corners: fan between the normals of the adjacent edges.
    for (int i = 0; i < shadow.n; ++i) {
        const int prev = (i + shadow.n - 1) % shadow.n;
        QPointF n0 = edgeNormal(prev);
        const QPointF n1 = edgeNormal(i);
        if (n0.isNull() || n1.isNull())
            continue;
        const qreal a0 = std::atan2(n0.y(), n0.x());
        qreal a1 = std::atan2(n1.y(), n1.x());
        // Sweep the short way round (convex corner: turn of less than pi).
        qreal sweep = a1 - a0;
        while (sweep > kPi)
            sweep -= 2 * kPi;
        while (sweep < -kPi)
            sweep += 2 * kPi;
        if (std::abs(sweep) < 1e-3)
            continue;
        const QPointF c = shadow.v[std::size_t(i)].p;
        constexpr int kSteps = 3;
        for (int s = 0; s < kSteps; ++s) {
            const qreal b0 = a0 + sweep * s / kSteps;
            const qreal b1 = a0 + sweep * (s + 1) / kSteps;
            Poly fan;
            fan.add(c, alpha);
            fan.add(c + QPointF(std::cos(b0), std::sin(b0)) * blur, 0);
            fan.add(c + QPointF(std::cos(b1), std::sin(b1)) * blur, 0);
            emitClipped(fan, bookRect, vertices, indices);
        }
    }
}

} // namespace flipx
