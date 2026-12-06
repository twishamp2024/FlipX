// GestureController: zones, direction rules, thresholds, velocity.
#include "animation/GestureController.h"

#include <gtest/gtest.h>

using namespace flipx;
using Intent = GestureController::Intent;

namespace {

// Double page: left [0,400]x[0,500], right [400,800]x[0,500].
// Corner squares: 0.18 * 400 = 72 px.
GestureController makeDouble()
{
    GestureController g;
    g.setLayout(QRectF(0, 0, 400, 500), QRectF(400, 0, 400, 500), true);
    return g;
}

GestureController makeSingle()
{
    GestureController g;
    g.setLayout(QRectF(), QRectF(100, 0, 400, 500), false);
    return g;
}

} // namespace

TEST(GestureController, PressOutsidePagesIsNotTracked)
{
    GestureController g = makeDouble();
    EXPECT_FALSE(g.press({900, 250}, 0));
    EXPECT_FALSE(g.isTracking());
    EXPECT_FALSE(g.press({400, 600}, 0));
}

TEST(GestureController, RightBottomCornerDragsForward)
{
    GestureController g = makeDouble();
    ASSERT_TRUE(g.press({790, 490}, 0));
    EXPECT_EQ(g.move({780, 486}, 16), Intent::DragForward);
    EXPECT_TRUE(g.isDragging());
    EXPECT_EQ(g.dragDirection(), TurnDirection::Forward);
    EXPECT_EQ(g.grabCorner(), GrabCorner::Bottom);
    // Reported once only.
    EXPECT_EQ(g.move({700, 470}, 32), Intent::None);
    EXPECT_EQ(g.release({650, 460}, 48), Intent::None);
    EXPECT_TRUE(g.wasDragging());
    EXPECT_FALSE(g.isTracking());
}

TEST(GestureController, RightTopCorner)
{
    GestureController g = makeDouble();
    ASSERT_TRUE(g.press({795, 5}, 0));
    EXPECT_EQ(g.move({785, 12}, 16), Intent::DragForward);
    EXPECT_EQ(g.grabCorner(), GrabCorner::Top);
}

TEST(GestureController, LeftCornerDragsBackward)
{
    GestureController g = makeDouble();
    ASSERT_TRUE(g.press({10, 490}, 0));
    EXPECT_EQ(g.move({20, 485}, 16), Intent::DragBackward);
    EXPECT_EQ(g.dragDirection(), TurnDirection::Backward);
    EXPECT_EQ(g.grabCorner(), GrabCorner::Bottom);
}

TEST(GestureController, EdgeDragAnywhereOnPage)
{
    GestureController g = makeDouble();
    ASSERT_TRUE(g.press({600, 250}, 0));
    EXPECT_EQ(g.move({590, 251}, 16), Intent::DragForward);
    EXPECT_EQ(g.grabCorner(), GrabCorner::Edge);
    EXPECT_DOUBLE_EQ(g.grabY(), 0.5);

    ASSERT_TRUE(g.press({200, 100}, 100));
    EXPECT_EQ(g.move({215, 101}, 116), Intent::DragBackward);
    EXPECT_EQ(g.grabCorner(), GrabCorner::Edge);
    EXPECT_DOUBLE_EQ(g.grabY(), 0.2);
}

TEST(GestureController, ClicksTurnBySide)
{
    GestureController g = makeDouble();
    ASSERT_TRUE(g.press({600, 250}, 0));
    EXPECT_EQ(g.move({602, 251}, 30), Intent::None); // under the threshold
    EXPECT_EQ(g.release({603, 251}, 100), Intent::ClickForward);
    EXPECT_FALSE(g.wasDragging());

    ASSERT_TRUE(g.press({200, 250}, 1000));
    EXPECT_EQ(g.release({200, 250}, 1100), Intent::ClickBackward);
}

TEST(GestureController, LongPressIsNotAClick)
{
    GestureController g = makeDouble();
    ASSERT_TRUE(g.press({600, 250}, 0));
    EXPECT_EQ(g.release({600, 250}, 800), Intent::None);
}

TEST(GestureController, DragStartThreshold)
{
    GestureController g = makeDouble();
    ASSERT_TRUE(g.press({600, 250}, 0));
    EXPECT_EQ(g.move({595, 250}, 16), Intent::None); // 5 px <= 6 px
    EXPECT_FALSE(g.isDragging());
    EXPECT_EQ(g.move({593, 250}, 32), Intent::DragForward); // 7 px
}

TEST(GestureController, OutwardDragIsIgnored)
{
    GestureController g = makeDouble();
    ASSERT_TRUE(g.press({600, 250}, 0));
    EXPECT_EQ(g.move({620, 250}, 16), Intent::None); // away from the spine
    EXPECT_FALSE(g.isDragging());
    EXPECT_EQ(g.move({500, 250}, 32), Intent::None); // coming back does not start a turn
    EXPECT_EQ(g.release({500, 250}, 48), Intent::None); // and it is no click either
    EXPECT_FALSE(g.wasDragging());

    // Same on the left page (outward = leftward).
    ASSERT_TRUE(g.press({200, 250}, 100));
    EXPECT_EQ(g.move({180, 250}, 116), Intent::None);
    EXPECT_FALSE(g.isDragging());
}

TEST(GestureController, VerticalScrollIsNotHijacked)
{
    GestureController g = makeDouble();
    ASSERT_TRUE(g.press({600, 250}, 0));
    EXPECT_EQ(g.move({598, 290}, 16), Intent::None);
    EXPECT_FALSE(g.isDragging());
    EXPECT_EQ(g.release({598, 300}, 30), Intent::None);
}

TEST(GestureController, DragToTurnOffLeavesOnlyCorners)
{
    GestureController g = makeDouble();
    GestureController::Config cfg;
    cfg.dragToTurn = false;
    g.setConfig(cfg);
    ASSERT_TRUE(g.press({600, 250}, 0));
    EXPECT_EQ(g.move({580, 250}, 16), Intent::None);
    ASSERT_TRUE(g.press({790, 490}, 100));
    EXPECT_EQ(g.move({770, 485}, 116), Intent::DragForward);
    // Clicks still work.
    ASSERT_TRUE(g.press({600, 250}, 200));
    EXPECT_EQ(g.release({600, 250}, 250), Intent::ClickForward);
}

TEST(GestureController, CornerInteractionOffTreatsCornersAsEdge)
{
    GestureController g = makeDouble();
    GestureController::Config cfg;
    cfg.cornerInteraction = false;
    g.setConfig(cfg);
    ASSERT_TRUE(g.press({790, 490}, 0));
    EXPECT_EQ(g.move({770, 488}, 16), Intent::DragForward);
    EXPECT_EQ(g.grabCorner(), GrabCorner::Edge);
    TurnDirection d;
    GrabCorner c;
    EXPECT_FALSE(g.hitCorner({790, 490}, &d, &c));
}

TEST(GestureController, SinglePageHalves)
{
    GestureController g = makeSingle();
    ASSERT_TRUE(g.press({450, 250}, 0));
    EXPECT_EQ(g.release({450, 250}, 50), Intent::ClickForward);
    ASSERT_TRUE(g.press({150, 250}, 100));
    EXPECT_EQ(g.release({150, 250}, 150), Intent::ClickBackward);

    // Corners are the single page's own corners.
    ASSERT_TRUE(g.press({495, 495}, 200));
    EXPECT_EQ(g.move({480, 490}, 216), Intent::DragForward);
    EXPECT_EQ(g.grabCorner(), GrabCorner::Bottom);
    ASSERT_TRUE(g.press({105, 5}, 300));
    EXPECT_EQ(g.move({120, 8}, 316), Intent::DragBackward);
    EXPECT_EQ(g.grabCorner(), GrabCorner::Top);
    // Outside the page.
    EXPECT_FALSE(g.press({50, 250}, 400));
}

TEST(GestureController, HitCorner)
{
    GestureController g = makeDouble();
    TurnDirection d = TurnDirection::Backward;
    GrabCorner c = GrabCorner::Edge;
    EXPECT_TRUE(g.hitCorner({780, 480}, &d, &c));
    EXPECT_EQ(d, TurnDirection::Forward);
    EXPECT_EQ(c, GrabCorner::Bottom);
    EXPECT_TRUE(g.hitCorner({20, 20}, &d, &c));
    EXPECT_EQ(d, TurnDirection::Backward);
    EXPECT_EQ(c, GrabCorner::Top);
    EXPECT_FALSE(g.hitCorner({600, 250}, &d, &c));
    // Spine-side corners are not grabbable.
    EXPECT_FALSE(g.hitCorner({410, 490}, &d, &c));
    EXPECT_FALSE(g.hitCorner({390, 490}, &d, &c));
}

TEST(GestureController, VelocityIsSmoothed)
{
    GestureController g = makeDouble();
    ASSERT_TRUE(g.press({700, 250}, 0));
    qint64 t = 0;
    QPointF p(700, 250);
    for (int i = 0; i < 12; ++i) {
        t += 10;
        p.rx() -= 10;
        g.move(p, t);
    }
    EXPECT_NEAR(g.velocity().x(), -1000.0, 1.0);
    EXPECT_NEAR(g.velocity().y(), 0.0, 1e-9);
    // The pointer stops for 120 ms: the release sees a much smaller velocity.
    g.release(p, t + 120);
    EXPECT_GT(g.velocity().x(), -400.0);
}
