// PageCurlEngine: geometry of the turning page.
#include "animation/PageCurlEngine.h"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <random>

using namespace flipx;

namespace {

constexpr qreal kW = 400;
constexpr qreal kH = 520;
constexpr qreal kPi = std::numbers::pi_v<qreal>;

PageCurlEngine makeEngine()
{
    PageCurlEngine e;
    e.setPageSize(QSizeF(kW, kH));
    return e;
}

qreal dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }
qreal dot(QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); }

} // namespace

TEST(PageCurlEngine, RestAndTurnedPoints)
{
    const PageCurlEngine e = makeEngine();
    EXPECT_EQ(e.restPoint(GrabCorner::Bottom), QPointF(kW, kH));
    EXPECT_EQ(e.restPoint(GrabCorner::Top), QPointF(kW, 0));
    EXPECT_EQ(e.restPoint(GrabCorner::Edge, 123), QPointF(kW, 123));
    EXPECT_EQ(e.restPoint(GrabCorner::Edge, -50), QPointF(kW, 0));
    EXPECT_EQ(e.restPoint(GrabCorner::Edge, 9999), QPointF(kW, kH));
    EXPECT_EQ(e.turnedPoint(GrabCorner::Bottom), QPointF(-kW, kH));
    EXPECT_EQ(e.turnedPoint(GrabCorner::Top), QPointF(-kW, 0));
    EXPECT_EQ(e.turnedPoint(GrabCorner::Edge, 200), QPointF(-kW, 200));
}

TEST(PageCurlEngine, ProgressFor)
{
    const PageCurlEngine e = makeEngine();
    EXPECT_DOUBLE_EQ(e.progressFor({kW, 0}), 0.0);
    EXPECT_DOUBLE_EQ(e.progressFor({0, 100}), 0.5);
    EXPECT_DOUBLE_EQ(e.progressFor({-kW, kH}), 1.0);
    EXPECT_DOUBLE_EQ(e.progressFor({2 * kW, 0}), 0.0);
    EXPECT_DOUBLE_EQ(e.progressFor({-3 * kW, 0}), 1.0);
    EXPECT_DOUBLE_EQ(e.progressFor({std::nan(""), 0}), 0.0);
}

TEST(PageCurlEngine, RadiusFlatAtEnds)
{
    const PageCurlEngine e = makeEngine();
    EXPECT_NEAR(e.radiusFor(0), 0, 1e-9);
    EXPECT_NEAR(e.radiusFor(1), 0, 1e-6);
    EXPECT_NEAR(e.radiusFor(0.5), e.radiusFactor() * kW, 1e-9);
    EXPECT_GT(e.radiusFor(0.1), 0);
}

TEST(PageCurlEngine, PathPointEndpointsAndProgress)
{
    const PageCurlEngine e = makeEngine();
    for (const GrabCorner c : {GrabCorner::Bottom, GrabCorner::Top, GrabCorner::Edge}) {
        const qreal edgeY = 260;
        EXPECT_LT(dist(e.pathPoint(0, c, edgeY), e.restPoint(c, edgeY)), 1e-9);
        EXPECT_LT(dist(e.pathPoint(1, c, edgeY), e.turnedPoint(c, edgeY)), 1e-6);
        for (int i = 0; i <= 20; ++i) {
            const qreal p = i / 20.0;
            const QPointF pt = e.pathPoint(p, c, edgeY);
            EXPECT_NEAR(e.progressFor(pt), p, 1e-6) << "p=" << p;
            // The path is feasible.
            EXPECT_LT(dist(e.constrain(pt, c, edgeY), pt), 1e-6);
        }
    }
    // The corner lifts toward the page centre mid-turn.
    EXPECT_LT(e.pathPoint(0.5, GrabCorner::Bottom).y(), kH - 1);
    EXPECT_GT(e.pathPoint(0.5, GrabCorner::Top).y(), 1);
    EXPECT_DOUBLE_EQ(e.pathPoint(0.5, GrabCorner::Edge, 260).y(), 260);
}

TEST(PageCurlEngine, SpineConstraint)
{
    const PageCurlEngine e = makeEngine();
    const qreal diag = std::hypot(kW, kH);
    std::mt19937 rng(42);
    std::uniform_real_distribution<qreal> ux(-3 * kW, 3 * kW);
    std::uniform_real_distribution<qreal> uy(-2 * kH, 3 * kH);
    for (int i = 0; i < 2000; ++i) {
        const QPointF p(ux(rng), uy(rng));
        const QPointF b = e.constrain(p, GrabCorner::Bottom);
        EXPECT_LE(dist(b, {0, kH}), kW + 1e-6);
        EXPECT_LE(dist(b, {0, 0}), diag + 1e-6);
        EXPECT_LE(b.y(), kH + 1e-9);
        const QPointF t = e.constrain(p, GrabCorner::Top);
        EXPECT_LE(dist(t, {0, 0}), kW + 1e-6);
        EXPECT_LE(dist(t, {0, kH}), diag + 1e-6);
        EXPECT_GE(t.y(), -1e-9);
        const QPointF edge = e.constrain(p, GrabCorner::Edge, 300);
        EXPECT_DOUBLE_EQ(edge.y(), 300);
        EXPECT_LE(std::abs(edge.x()), kW + 1e-9);
    }
    // Feasible points are untouched.
    EXPECT_EQ(e.constrain({100, 400}, GrabCorner::Bottom), QPointF(100, 400));
    // Non-finite input falls back to rest.
    EXPECT_EQ(e.constrain({std::nan(""), 1}, GrabCorner::Bottom), e.restPoint(GrabCorner::Bottom));
}

TEST(PageCurlEngine, GrabbedCornerLandsOnDragPoint)
{
    const PageCurlEngine e = makeEngine();
    const QPointF drags[] = {{200, 420}, {0, 350}, {-150, 450}, {100, kH}, {-300, 480}, {50, 200}};
    for (const QPointF& d : drags) {
        const CurlState s = e.solve(d, GrabCorner::Bottom);
        ASSERT_TRUE(s.curled);
        ASSERT_GE(dist(s.corner0, s.drag), kPi * s.radius) << "test point must roll past the cylinder";
        const auto def = e.deform(s.corner0, s);
        EXPECT_LT(dist(def.pos, s.drag), 1e-6 * kW) << d.x() << "," << d.y();
        EXPECT_NEAR(def.z, 2 * s.radius, 1e-9);
        EXPECT_LT(def.normal.z(), 0); // the back of the page faces the viewer
    }
    // Top corner and edge grabs, too.
    const CurlState st = e.solve({-100, 80}, GrabCorner::Top);
    EXPECT_LT(dist(e.deform(st.corner0, st).pos, st.drag), 1e-6 * kW);
    const CurlState se = e.solve({-120, 999}, GrabCorner::Edge, 260);
    EXPECT_LT(dist(e.deform(se.corner0, se).pos, se.drag), 1e-6 * kW);
}

TEST(PageCurlEngine, EdgeGrabKeepsVerticalFold)
{
    const PageCurlEngine e = makeEngine();
    const CurlState s = e.solve({100, 0}, GrabCorner::Edge, 260);
    ASSERT_TRUE(s.curled);
    EXPECT_NEAR(s.direction.x(), 1.0, 1e-12);
    EXPECT_NEAR(s.direction.y(), 0.0, 1e-12);
    EXPECT_DOUBLE_EQ(s.drag.y(), 260);
}

TEST(PageCurlEngine, FlatAtStartAndEnd)
{
    const PageCurlEngine e = makeEngine();
    const CurlState rest = e.solve(e.restPoint(GrabCorner::Bottom), GrabCorner::Bottom);
    EXPECT_FALSE(rest.curled);
    const CurlState turned = e.solve(e.turnedPoint(GrabCorner::Bottom), GrabCorner::Bottom);
    for (int j = 0; j <= 10; ++j) {
        for (int i = 0; i <= 10; ++i) {
            const QPointF p(kW * i / 10.0, kH * j / 10.0);
            const auto a = e.deform(p, rest);
            EXPECT_EQ(a.pos, p);
            EXPECT_EQ(a.z, 0);
            const auto b = e.deform(p, turned);
            EXPECT_NEAR(b.pos.x(), -p.x(), 1e-3);
            EXPECT_NEAR(b.pos.y(), p.y(), 1e-3);
            EXPECT_NEAR(b.z, 0, 1e-3);
        }
    }
}

TEST(PageCurlEngine, DeformIsContinuousAtCylinderBoundaries)
{
    const PageCurlEngine e = makeEngine();
    const CurlState s = e.solve(e.pathPoint(0.4, GrabCorner::Bottom), GrabCorner::Bottom);
    ASSERT_TRUE(s.curled);
    ASSERT_GT(s.radius, 1);
    const QPointF u = s.direction;
    const QPointF v(-u.y(), u.x());
    const qreal eps = 1e-6;
    for (const qreal along : {-100.0, 0.0, 120.0}) {
        for (const qreal d0 : {0.0, kPi * s.radius}) {
            const QPointF base = s.axisPoint + v * along;
            const auto lo = e.deform(base + u * (d0 - eps), s);
            const auto hi = e.deform(base + u * (d0 + eps), s);
            EXPECT_LT(dist(lo.pos, hi.pos), 1e-4);
            EXPECT_NEAR(lo.z, hi.z, 1e-4);
            EXPECT_LT((lo.normal - hi.normal).length(), 1e-3);
        }
    }
}

TEST(PageCurlEngine, NormalsAreUnitLength)
{
    const PageCurlEngine e = makeEngine();
    for (const qreal p : {0.1, 0.3, 0.5, 0.7, 0.9}) {
        const CurlState s = e.solve(e.pathPoint(p, GrabCorner::Bottom), GrabCorner::Bottom);
        for (int j = 0; j <= 20; ++j) {
            for (int i = 0; i <= 20; ++i) {
                const auto d = e.deform(QPointF(kW * i / 20.0, kH * j / 20.0), s);
                EXPECT_NEAR(d.normal.length(), 1.0f, 1e-5f);
            }
        }
    }
}

TEST(PageCurlEngine, MeshIndicesValidAndSortedBackToFront)
{
    const PageCurlEngine e = makeEngine();
    std::vector<CurlVertex> vertices;
    std::vector<std::uint16_t> indices;
    const int cols = 20, rows = 26;
    const QPointF origin(30, 40);
    for (const qreal p : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        const CurlState s = e.solve(e.pathPoint(p, GrabCorner::Bottom), GrabCorner::Bottom);
        e.buildMesh(s, cols, rows, origin, vertices, indices);
        // The grid, plus two vertices and two triangles per triangle split at
        // the curl axis.
        const std::size_t grid = std::size_t((cols + 1) * (rows + 1));
        ASSERT_GE(vertices.size(), grid);
        ASSERT_EQ(indices.size() % 3, 0u);
        ASSERT_EQ(indices.size(), std::size_t(cols * rows * 6) + (vertices.size() - grid) * 3);
        if (s.curled) {
            // No triangle straddles the axis: each lies on one side of d = 0.
            for (std::size_t t = 0; t < indices.size(); t += 3) {
                qreal lo = 1e300, hi = -1e300;
                for (int k = 0; k < 3; ++k) {
                    const CurlVertex& cv = vertices[indices[t + std::size_t(k)]];
                    const qreal d = dot(QPointF(cv.u * kW, cv.v * kH) - s.axisPoint, s.direction);
                    lo = std::min(lo, d);
                    hi = std::max(hi, d);
                }
                ASSERT_FALSE(lo < -1e-3 && hi > 1e-3) << "triangle crosses the axis: " << lo << " .. " << hi;
            }
        }
        for (const auto idx : indices)
            ASSERT_LT(idx, vertices.size());
        // Mean signed distance past the axis must be non-decreasing.
        qreal prev = -1e300;
        for (std::size_t t = 0; t < indices.size(); t += 3) {
            qreal sum = 0;
            for (int k = 0; k < 3; ++k) {
                const CurlVertex& cv = vertices[indices[t + std::size_t(k)]];
                const QPointF model(cv.u * kW, cv.v * kH);
                sum += s.curled ? dot(model - s.axisPoint, s.direction) : 0;
            }
            const qreal mean = sum / 3;
            EXPECT_GE(mean, prev - 1e-3);
            prev = mean;
        }
        // Flat-front prefix.
        const std::size_t flat = PageCurlEngine::flatFrontIndexCount(vertices, indices);
        ASSERT_EQ(flat % 3, 0u);
        for (std::size_t t = 0; t < indices.size(); t += 3) {
            const float mc = (vertices[indices[t]].curl + vertices[indices[t + 1]].curl + vertices[indices[t + 2]].curl) / 3;
            if (t < flat)
                EXPECT_LT(mc, 0.0f);
            else
                EXPECT_GE(mc, 0.0f);
        }
        // Positions are offset by origin: the hinge vertex (u=0, v=0) stays put.
        EXPECT_NEAR(vertices[0].x, origin.x(), 1e-3);
        EXPECT_NEAR(vertices[0].y, origin.y(), 1e-3);
    }
}

TEST(PageCurlEngine, MeshVertexCountStaysAddressable)
{
    const PageCurlEngine e = makeEngine();
    std::vector<CurlVertex> vertices;
    std::vector<std::uint16_t> indices;
    const CurlState s = e.solve(e.pathPoint(0.5, GrabCorner::Bottom), GrabCorner::Bottom);
    e.buildMesh(s, 1000, 1000, {}, vertices, indices);
    EXPECT_LT(vertices.size(), 65536u);
    EXPECT_GT(vertices.size(), 1000u);
    for (const auto idx : indices)
        ASSERT_LT(idx, vertices.size());
}

TEST(PageCurlEngine, MeshReusesBuffers)
{
    const PageCurlEngine e = makeEngine();
    std::vector<CurlVertex> vertices;
    std::vector<std::uint16_t> indices;
    e.buildMesh(e.solve(e.pathPoint(0.3, GrabCorner::Bottom), GrabCorner::Bottom), 44, 56, {}, vertices, indices);
    const CurlVertex* vp = vertices.data();
    const std::uint16_t* ip = indices.data();
    for (int i = 0; i < 10; ++i)
        e.buildMesh(e.solve(e.pathPoint(0.3 + i * 0.05, GrabCorner::Bottom), GrabCorner::Bottom), 44, 56, {}, vertices,
                    indices);
    EXPECT_EQ(vertices.data(), vp);
    EXPECT_EQ(indices.data(), ip);
}

TEST(PageCurlEngine, ShadowsAreClippedToTheirRects)
{
    const PageCurlEngine e = makeEngine();
    const QPointF origin(kW, 20); // double page: spine at x = W
    const QRectF reveal(origin.x(), origin.y(), kW, kH);
    const QRectF book(origin.x() - kW, origin.y(), 2 * kW, kH);
    for (const qreal p : {0.05, 0.25, 0.5, 0.75, 0.95}) {
        for (const GrabCorner c : {GrabCorner::Bottom, GrabCorner::Top, GrabCorner::Edge}) {
            const CurlState s = e.solve(e.pathPoint(p, c, kH / 2), c, kH / 2);
            std::vector<ShadowVertex> fv, lv;
            std::vector<std::uint16_t> fi, li;
            e.appendFoldShadow(s, origin, reveal, 1.0, fv, fi);
            e.appendFlapShadow(s, origin, book, 1.0, lv, li);
            EXPECT_FALSE(fv.empty()) << "p=" << p;
            for (const ShadowVertex& v : fv) {
                EXPECT_GE(v.x, reveal.left() - 1e-3);
                EXPECT_LE(v.x, reveal.right() + 1e-3);
                EXPECT_GE(v.y, reveal.top() - 1e-3);
                EXPECT_LE(v.y, reveal.bottom() + 1e-3);
                EXPECT_GE(v.alpha, 0.0f);
                EXPECT_LE(v.alpha, 1.0f);
            }
            for (const auto idx : fi)
                ASSERT_LT(idx, fv.size());
            for (const ShadowVertex& v : lv) {
                EXPECT_GE(v.x, book.left() - 1e-3);
                EXPECT_LE(v.x, book.right() + 1e-3);
                EXPECT_GE(v.y, book.top() - 1e-3);
                EXPECT_LE(v.y, book.bottom() + 1e-3);
                EXPECT_GE(v.alpha, 0.0f);
                EXPECT_LE(v.alpha, 1.0f);
            }
            for (const auto idx : li)
                ASSERT_LT(idx, lv.size());

            // buildShadows() == both halves.
            std::vector<ShadowVertex> all;
            std::vector<std::uint16_t> ai;
            e.buildShadows(s, origin, reveal, book, 1.0, all, ai);
            EXPECT_EQ(all.size(), fv.size() + lv.size());
            EXPECT_EQ(ai.size(), fi.size() + li.size());
        }
    }
    // A flat page casts nothing; strength 0 casts nothing.
    std::vector<ShadowVertex> v;
    std::vector<std::uint16_t> i;
    e.buildShadows(e.solve(e.restPoint(GrabCorner::Bottom), GrabCorner::Bottom), origin, reveal, book, 1.0, v, i);
    EXPECT_TRUE(v.empty());
    e.buildShadows(e.solve(e.pathPoint(0.5, GrabCorner::Bottom), GrabCorner::Bottom), origin, reveal, book, 0.0, v, i);
    EXPECT_TRUE(v.empty());
}
