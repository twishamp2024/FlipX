// Pure-logic tests for the reader module: ReadingLayout spread arithmetic,
// NavigationController (boundaries, history), ZoomController (steps, fit
// modes, clamping) and the OutlineModel / SearchResultsModel list models.
#include "reader/NavigationController.h"
#include "reader/ReaderModels.h"
#include "reader/ReadingLayout.h"
#include "reader/ZoomController.h"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

using namespace flipx;

namespace {

Spread sp(int a, int b)
{
    return Spread{a, b};
}

// Every spread of a layout, walked with next() from first().
QList<Spread> walkForward(const ReadingLayout& l)
{
    QList<Spread> out;
    if (l.spreadCount() == 0)
        return out;
    Spread s = l.first();
    out.append(s);
    while (const auto n = l.next(s)) {
        s = *n;
        out.append(s);
        if (out.size() > 10000)
            break; // safety net against an infinite loop
    }
    return out;
}

} // namespace

// GoogleTest prints QString / Spread values in failure messages through these.
QT_BEGIN_NAMESPACE
inline void PrintTo(const QString& s, std::ostream* os)
{
    *os << '"' << s.toStdString() << '"';
}
QT_END_NAMESPACE

namespace flipx {
void PrintTo(const Spread& s, std::ostream* os)
{
    *os << "{" << s.first << "," << s.second << "}";
}
} // namespace flipx

// ===================================================================== strings

TEST(ReadingLayoutStrings, LayoutModeRoundTrip)
{
    for (LayoutMode m : {LayoutMode::Single, LayoutMode::Double, LayoutMode::Continuous})
        EXPECT_EQ(layoutModeFromString(toString(m), LayoutMode::Single == m ? LayoutMode::Double : LayoutMode::Single), m);
    EXPECT_EQ(toString(LayoutMode::Single), QStringLiteral("single"));
    EXPECT_EQ(toString(LayoutMode::Double), QStringLiteral("double"));
    EXPECT_EQ(toString(LayoutMode::Continuous), QStringLiteral("continuous"));
    EXPECT_EQ(layoutModeFromString(QStringLiteral("  DOUBLE "), LayoutMode::Single), LayoutMode::Double);
    EXPECT_EQ(layoutModeFromString(QStringLiteral("bogus"), LayoutMode::Single), LayoutMode::Single);
    EXPECT_EQ(layoutModeFromString(QString()), LayoutMode::Double);
}

TEST(ReadingLayoutStrings, CoverModeRoundTrip)
{
    for (CoverMode m : {CoverMode::Auto, CoverMode::CoverAlone, CoverMode::NoCover})
        EXPECT_EQ(coverModeFromString(toString(m), m == CoverMode::Auto ? CoverMode::NoCover : CoverMode::Auto), m);
    EXPECT_EQ(toString(CoverMode::Auto), QStringLiteral("auto"));
    EXPECT_EQ(toString(CoverMode::CoverAlone), QStringLiteral("coverAlone"));
    EXPECT_EQ(toString(CoverMode::NoCover), QStringLiteral("noCover"));
    EXPECT_EQ(coverModeFromString(QStringLiteral("COVERALONE")), CoverMode::CoverAlone);
    EXPECT_EQ(coverModeFromString(QStringLiteral("x"), CoverMode::NoCover), CoverMode::NoCover);
}

// =============================================================== ReadingLayout

TEST(ReadingLayout, EmptyDocumentIsSafe)
{
    for (LayoutMode mode : {LayoutMode::Single, LayoutMode::Double, LayoutMode::Continuous}) {
        ReadingLayout l(mode, 0);
        EXPECT_EQ(l.spreadCount(), 0);
        EXPECT_TRUE(l.spreadForPage(0).isEmpty());
        EXPECT_TRUE(l.spreadForPage(7).isEmpty());
        EXPECT_TRUE(l.first().isEmpty());
        EXPECT_TRUE(l.last().isEmpty());
        EXPECT_FALSE(l.next(sp(0, -1)).has_value());
        EXPECT_FALSE(l.previous(sp(0, -1)).has_value());
        EXPECT_FALSE(l.next(Spread{}).has_value());
        EXPECT_EQ(l.spreadIndex(sp(0, 1)), -1);
        EXPECT_TRUE(l.spreadAt(0).isEmpty());
    }
    ReadingLayout negative(LayoutMode::Single, -5);
    EXPECT_EQ(negative.pageCount(), 0);
}

TEST(ReadingLayout, SingleModeOnePagePerSpread)
{
    ReadingLayout l(LayoutMode::Single, 3);
    EXPECT_EQ(l.spreadCount(), 3);
    EXPECT_EQ(l.spreadForPage(1), sp(1, -1));
    EXPECT_EQ(l.spreadForPage(-4), sp(0, -1)); // clamped
    EXPECT_EQ(l.spreadForPage(99), sp(2, -1)); // clamped
    EXPECT_EQ(l.first(), sp(0, -1));
    EXPECT_EQ(l.last(), sp(2, -1));
    EXPECT_EQ(l.next(sp(0, -1)), sp(1, -1));
    EXPECT_FALSE(l.next(sp(2, -1)).has_value());
    EXPECT_EQ(l.previous(sp(2, -1)), sp(1, -1));
    EXPECT_FALSE(l.previous(sp(0, -1)).has_value());
    EXPECT_EQ(l.spreadIndex(sp(2, -1)), 2);
    EXPECT_EQ(l.spreadAt(1), sp(1, -1));
    EXPECT_TRUE(l.spreadAt(3).isEmpty());
    EXPECT_TRUE(l.spreadAt(-1).isEmpty());
    EXPECT_FALSE(l.isDouble());
}

TEST(ReadingLayout, ContinuousBehavesLikeSingle)
{
    ReadingLayout c(LayoutMode::Continuous, 4, CoverMode::CoverAlone);
    ReadingLayout s(LayoutMode::Single, 4, CoverMode::CoverAlone);
    EXPECT_EQ(walkForward(c), walkForward(s));
    EXPECT_EQ(c.spreadCount(), 4);
}

TEST(ReadingLayout, SinglePageDocument)
{
    ReadingLayout single(LayoutMode::Single, 1);
    EXPECT_EQ(single.spreadCount(), 1);
    EXPECT_EQ(single.first(), single.last());
    EXPECT_FALSE(single.next(single.first()).has_value());
    EXPECT_FALSE(single.previous(single.first()).has_value());

    ReadingLayout autoCover(LayoutMode::Double, 1, CoverMode::Auto);
    EXPECT_FALSE(autoCover.coverAlone()); // < 3 pages
    EXPECT_EQ(autoCover.spreadForPage(0), sp(0, -1));
    EXPECT_EQ(autoCover.spreadCount(), 1);

    ReadingLayout cover(LayoutMode::Double, 1, CoverMode::CoverAlone);
    EXPECT_EQ(cover.spreadForPage(0), sp(-1, 0));
    EXPECT_EQ(cover.spreadCount(), 1);
    EXPECT_FALSE(cover.next(cover.first()).has_value());
    EXPECT_EQ(ReadingLayout::anchorPage(cover.first()), 0);
}

TEST(ReadingLayout, TwoPageDocument)
{
    ReadingLayout autoCover(LayoutMode::Double, 2, CoverMode::Auto, true);
    EXPECT_FALSE(autoCover.coverAlone());
    EXPECT_EQ(walkForward(autoCover), (QList<Spread>{sp(0, 1)}));

    ReadingLayout cover(LayoutMode::Double, 2, CoverMode::CoverAlone);
    EXPECT_EQ(walkForward(cover), (QList<Spread>{sp(-1, 0), sp(1, -1)}));
    EXPECT_EQ(cover.spreadCount(), 2);

    ReadingLayout noCover(LayoutMode::Double, 2, CoverMode::NoCover);
    EXPECT_EQ(walkForward(noCover), (QList<Spread>{sp(0, 1)}));
}

TEST(ReadingLayout, DoubleCoverAloneEvenCount)
{
    ReadingLayout l(LayoutMode::Double, 6, CoverMode::CoverAlone);
    EXPECT_TRUE(l.coverAlone());
    const QList<Spread> expected{sp(-1, 0), sp(1, 2), sp(3, 4), sp(5, -1)};
    EXPECT_EQ(walkForward(l), expected);
    EXPECT_EQ(l.spreadCount(), 4);
    for (int i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(l.spreadAt(i), expected.at(i));
        EXPECT_EQ(l.spreadIndex(expected.at(i)), i);
    }
    EXPECT_EQ(l.spreadForPage(0), sp(-1, 0));
    EXPECT_EQ(l.spreadForPage(2), sp(1, 2));
    EXPECT_EQ(l.spreadForPage(3), sp(3, 4));
    EXPECT_EQ(l.spreadForPage(5), sp(5, -1));
    EXPECT_EQ(l.spreadForPage(42), sp(5, -1));
    EXPECT_EQ(l.spreadForPage(-1), sp(-1, 0));
    EXPECT_EQ(l.last(), sp(5, -1));
    EXPECT_EQ(ReadingLayout::anchorPage(sp(-1, 0)), 0);
    EXPECT_EQ(ReadingLayout::anchorPage(sp(5, -1)), 5);
}

TEST(ReadingLayout, DoubleCoverAloneOddCount)
{
    ReadingLayout l(LayoutMode::Double, 5, CoverMode::CoverAlone);
    EXPECT_EQ(walkForward(l), (QList<Spread>{sp(-1, 0), sp(1, 2), sp(3, 4)}));
    EXPECT_EQ(l.spreadCount(), 3);
    EXPECT_EQ(l.last(), sp(3, 4));
    EXPECT_FALSE(l.next(sp(3, 4)).has_value());
    EXPECT_EQ(l.previous(sp(1, 2)), sp(-1, 0));
    EXPECT_FALSE(l.previous(sp(-1, 0)).has_value());
}

TEST(ReadingLayout, DoubleNoCover)
{
    ReadingLayout odd(LayoutMode::Double, 5, CoverMode::NoCover);
    EXPECT_EQ(walkForward(odd), (QList<Spread>{sp(0, 1), sp(2, 3), sp(4, -1)}));
    EXPECT_EQ(odd.spreadCount(), 3);
    EXPECT_EQ(odd.spreadForPage(3), sp(2, 3));

    ReadingLayout even(LayoutMode::Double, 6, CoverMode::NoCover);
    EXPECT_EQ(walkForward(even), (QList<Spread>{sp(0, 1), sp(2, 3), sp(4, 5)}));
    EXPECT_EQ(even.spreadCount(), 3);
    EXPECT_EQ(even.previous(sp(4, 5)), sp(2, 3));
}

TEST(ReadingLayout, AutoCoverRule)
{
    ReadingLayout portrait(LayoutMode::Double, 10, CoverMode::Auto, true);
    EXPECT_TRUE(portrait.coverAlone());
    EXPECT_EQ(portrait.first(), sp(-1, 0));

    ReadingLayout landscape(LayoutMode::Double, 10, CoverMode::Auto, false);
    EXPECT_FALSE(landscape.coverAlone());
    EXPECT_EQ(landscape.first(), sp(0, 1));

    ReadingLayout small(LayoutMode::Double, 2, CoverMode::Auto, true);
    EXPECT_FALSE(small.coverAlone());

    ReadingLayout three(LayoutMode::Double, 3, CoverMode::Auto, true);
    EXPECT_TRUE(three.coverAlone());
    EXPECT_EQ(walkForward(three), (QList<Spread>{sp(-1, 0), sp(1, 2)}));

    // Explicit modes ignore the orientation.
    ReadingLayout forced(LayoutMode::Double, 10, CoverMode::CoverAlone, false);
    EXPECT_TRUE(forced.coverAlone());
}

TEST(ReadingLayout, SpreadCountMatchesWalkForManyCounts)
{
    for (int n = 0; n <= 25; ++n) {
        for (CoverMode cover : {CoverMode::CoverAlone, CoverMode::NoCover, CoverMode::Auto}) {
            for (LayoutMode mode : {LayoutMode::Single, LayoutMode::Double}) {
                ReadingLayout l(mode, n, cover);
                const QList<Spread> all = walkForward(l);
                ASSERT_EQ(int(all.size()), l.spreadCount()) << "n=" << n;
                // Every page appears exactly once, in order.
                QList<int> pages;
                for (const Spread& s : all) {
                    for (int p : {s.first, s.second})
                        if (p >= 0)
                            pages.append(p);
                    EXPECT_EQ(l.spreadForPage(ReadingLayout::anchorPage(s)), s);
                }
                ASSERT_EQ(int(pages.size()), n);
                for (int i = 0; i < n; ++i)
                    EXPECT_EQ(pages.at(i), i);
                // previous() walks back the same way.
                if (!all.isEmpty()) {
                    Spread s = l.last();
                    int steps = 0;
                    while (const auto p = l.previous(s)) {
                        s = *p;
                        ++steps;
                    }
                    EXPECT_EQ(steps, int(all.size()) - 1);
                    EXPECT_EQ(s, l.first());
                }
            }
        }
    }
}

TEST(ReadingLayout, NextAcceptsSpreadsFromAnotherLayout)
{
    ReadingLayout l(LayoutMode::Double, 6, CoverMode::CoverAlone);
    // A single-page spread holding page 0 / 2 (e.g. after a layout switch).
    EXPECT_EQ(l.next(sp(0, -1)), sp(1, 2));
    EXPECT_EQ(l.next(sp(2, -1)), sp(3, 4));
    EXPECT_EQ(l.previous(sp(2, -1)), sp(-1, 0));
    // Empty spread: next starts at the beginning, previous has nothing.
    EXPECT_EQ(l.next(Spread{}), l.first());
    EXPECT_FALSE(l.previous(Spread{}).has_value());
    // Out-of-range spreads do not crash.
    EXPECT_FALSE(l.next(sp(50, 51)).has_value());
    EXPECT_EQ(l.previous(sp(50, 51)), l.last());
}

// ======================================================== NavigationController

TEST(NavigationController, EmptyDocument)
{
    NavigationController nav;
    nav.reset(0);
    EXPECT_EQ(nav.pageCount(), 0);
    EXPECT_FALSE(nav.canGoNext());
    EXPECT_FALSE(nav.canGoPrevious());
    EXPECT_FALSE(nav.next());
    EXPECT_FALSE(nav.previous());
    EXPECT_FALSE(nav.first());
    EXPECT_FALSE(nav.last());
    EXPECT_FALSE(nav.goToPage(0));
    EXPECT_FALSE(nav.goBack());
    EXPECT_FALSE(nav.goForward());
    nav.setCurrentPageExact(3);
    EXPECT_EQ(nav.currentPage(), 0);
}

TEST(NavigationController, SingleModeBoundaries)
{
    NavigationController nav;
    nav.setLayoutMode(LayoutMode::Single);
    nav.reset(3);
    int changes = 0;
    QObject::connect(&nav, &NavigationController::currentPageChanged, [&changes](int) { ++changes; });

    EXPECT_EQ(nav.currentPage(), 0);
    EXPECT_FALSE(nav.canGoPrevious());
    EXPECT_FALSE(nav.previous());
    EXPECT_TRUE(nav.next());
    EXPECT_EQ(nav.currentPage(), 1);
    EXPECT_TRUE(nav.next());
    EXPECT_EQ(nav.currentPage(), 2);
    EXPECT_FALSE(nav.canGoNext());
    EXPECT_FALSE(nav.next());
    EXPECT_EQ(nav.currentPage(), 2);
    EXPECT_FALSE(nav.last()); // already there
    EXPECT_TRUE(nav.first());
    EXPECT_EQ(nav.currentPage(), 0);
    EXPECT_FALSE(nav.first());
    EXPECT_TRUE(nav.last());
    EXPECT_EQ(nav.currentPage(), 2);
    EXPECT_EQ(changes, 4);

    EXPECT_FALSE(nav.goToPage(3));
    EXPECT_FALSE(nav.goToPage(-1));
    EXPECT_TRUE(nav.goToPage(1));
    EXPECT_EQ(nav.currentPage(), 1);
}

TEST(NavigationController, DoubleModeCoverAlone)
{
    NavigationController nav; // Double + Auto by default
    nav.reset(6);
    EXPECT_EQ(nav.currentSpread(), sp(-1, 0));
    EXPECT_TRUE(nav.next());
    EXPECT_EQ(nav.currentPage(), 1);
    EXPECT_EQ(nav.currentSpread(), sp(1, 2));
    EXPECT_TRUE(nav.next());
    EXPECT_EQ(nav.currentPage(), 3);
    EXPECT_TRUE(nav.next());
    EXPECT_EQ(nav.currentPage(), 5);
    EXPECT_EQ(nav.currentSpread(), sp(5, -1));
    EXPECT_FALSE(nav.next());
    EXPECT_TRUE(nav.previous());
    EXPECT_EQ(nav.currentPage(), 3);
    // goToPage anchors to the spread's lowest page.
    EXPECT_TRUE(nav.goToPage(2));
    EXPECT_EQ(nav.currentPage(), 1);
    EXPECT_TRUE(nav.goToPage(0));
    EXPECT_EQ(nav.currentSpread(), sp(-1, 0));
    EXPECT_FALSE(nav.previous());
}

TEST(NavigationController, DoubleModeNoCover)
{
    NavigationController nav;
    nav.setCoverMode(CoverMode::NoCover);
    nav.reset(5, 3);
    EXPECT_EQ(nav.currentPage(), 2); // start page re-anchored to (2,3)
    EXPECT_TRUE(nav.next());
    EXPECT_EQ(nav.currentSpread(), sp(4, -1));
    EXPECT_FALSE(nav.next());
    EXPECT_TRUE(nav.first());
    EXPECT_EQ(nav.currentSpread(), sp(0, 1));
}

TEST(NavigationController, LayoutChangeReanchors)
{
    NavigationController nav;
    nav.setLayoutMode(LayoutMode::Single);
    nav.reset(10, 4);
    EXPECT_EQ(nav.currentPage(), 4);
    nav.setLayoutMode(LayoutMode::Double); // cover alone: (3,4)
    EXPECT_EQ(nav.currentPage(), 3);
    EXPECT_EQ(nav.currentSpread(), sp(3, 4));
    nav.setCoverMode(CoverMode::NoCover); // (2,3)
    EXPECT_EQ(nav.currentPage(), 2);
    nav.setLayoutMode(LayoutMode::Single);
    EXPECT_EQ(nav.currentPage(), 2);
}

TEST(NavigationController, ResetClampsStartPage)
{
    NavigationController nav;
    nav.setLayoutMode(LayoutMode::Single);
    nav.reset(4, 99);
    EXPECT_EQ(nav.currentPage(), 3);
    nav.reset(4, -3);
    EXPECT_EQ(nav.currentPage(), 0);
}

TEST(NavigationController, HistoryBackAndForward)
{
    NavigationController nav;
    nav.setLayoutMode(LayoutMode::Single);
    nav.reset(10);
    int historySignals = 0;
    QObject::connect(&nav, &NavigationController::historyChanged, [&historySignals] { ++historySignals; });

    EXPECT_FALSE(nav.canGoBack());
    EXPECT_TRUE(nav.goToPage(5, true));
    EXPECT_TRUE(nav.canGoBack());
    EXPECT_FALSE(nav.canGoForward());
    EXPECT_GT(historySignals, 0);

    EXPECT_TRUE(nav.goBack());
    EXPECT_EQ(nav.currentPage(), 0);
    EXPECT_TRUE(nav.canGoForward());
    EXPECT_TRUE(nav.goForward());
    EXPECT_EQ(nav.currentPage(), 5);
    EXPECT_FALSE(nav.canGoForward());

    // A new jump clears the forward stack.
    EXPECT_TRUE(nav.goBack());
    EXPECT_TRUE(nav.canGoForward());
    EXPECT_TRUE(nav.goToPage(7, true));
    EXPECT_FALSE(nav.canGoForward());
    EXPECT_TRUE(nav.goBack());
    EXPECT_EQ(nav.currentPage(), 0);
    EXPECT_FALSE(nav.goBack());

    // Jumps without history and plain turns do not record anything.
    nav.reset(10);
    EXPECT_TRUE(nav.goToPage(3, false));
    EXPECT_TRUE(nav.next());
    EXPECT_FALSE(nav.canGoBack());
}

TEST(NavigationController, HistoryIsCapped)
{
    NavigationController nav;
    nav.setLayoutMode(LayoutMode::Single);
    nav.reset(300);
    for (int i = 1; i <= 150; ++i)
        ASSERT_TRUE(nav.goToPage(i, true));
    int back = 0;
    while (nav.goBack())
        ++back;
    EXPECT_EQ(back, 100);
    EXPECT_EQ(nav.currentPage(), 50); // the oldest kept entry
}

TEST(NavigationController, ResetClearsHistory)
{
    NavigationController nav;
    nav.setLayoutMode(LayoutMode::Single);
    nav.reset(10);
    nav.goToPage(5, true);
    nav.reset(3);
    EXPECT_FALSE(nav.canGoBack());
    EXPECT_FALSE(nav.goBack());
}

TEST(NavigationController, SetCurrentPageExactDoesNotReanchor)
{
    NavigationController nav;
    nav.setLayoutMode(LayoutMode::Continuous);
    nav.reset(8);
    nav.setCurrentPageExact(4);
    EXPECT_EQ(nav.currentPage(), 4);
    nav.setCurrentPageExact(100);
    EXPECT_EQ(nav.currentPage(), 7);
    nav.setCurrentPageExact(-5);
    EXPECT_EQ(nav.currentPage(), 0);
    EXPECT_FALSE(nav.canGoBack());
}

// ============================================================== ZoomController

TEST(ZoomController, Defaults)
{
    ZoomController z;
    EXPECT_EQ(z.mode(), ZoomController::Mode::FitPage);
    EXPECT_EQ(z.modeString(), QStringLiteral("fitPage"));
    EXPECT_DOUBLE_EQ(z.factor(), 1.0);
    EXPECT_FALSE(z.isZoomed());
}

TEST(ZoomController, StepsAreAscendingAndBounded)
{
    const QList<qreal>& s = ZoomController::steps();
    ASSERT_FALSE(s.isEmpty());
    EXPECT_DOUBLE_EQ(s.front(), ZoomController::kMin);
    EXPECT_DOUBLE_EQ(s.back(), ZoomController::kMax);
    EXPECT_TRUE(s.contains(1.0));
    for (int i = 1; i < s.size(); ++i)
        EXPECT_LT(s.at(i - 1), s.at(i));
}

TEST(ZoomController, FitModes)
{
    ZoomController z;
    z.setViewport(QSizeF(1000, 1000));
    z.setContentSize(QSizeF(500, 1000)); // fit page: 1.0, fit width: 2.0
    EXPECT_DOUBLE_EQ(z.contentScale(), 1.0);
    EXPECT_EQ(z.percent(), 75); // 1.0 / (96/72)

    z.fitWidth();
    EXPECT_EQ(z.modeString(), QStringLiteral("fitWidth"));
    EXPECT_DOUBLE_EQ(z.factor(), 2.0);
    EXPECT_DOUBLE_EQ(z.contentScale(), 2.0);
    EXPECT_EQ(z.percent(), 150);
    EXPECT_TRUE(z.isZoomed());

    // Fit modes follow the viewport.
    z.setViewport(QSizeF(500, 1000));
    EXPECT_DOUBLE_EQ(z.contentScale(), 1.0);
    EXPECT_DOUBLE_EQ(z.factor(), 1.0);

    z.fitPage();
    EXPECT_EQ(z.modeString(), QStringLiteral("fitPage"));
    EXPECT_FALSE(z.isZoomed());
}

TEST(ZoomController, ZoomStepsInAndOut)
{
    ZoomController z;
    z.zoomIn();
    EXPECT_EQ(z.modeString(), QStringLiteral("custom"));
    EXPECT_DOUBLE_EQ(z.factor(), 1.1);
    z.zoomIn();
    EXPECT_DOUBLE_EQ(z.factor(), 1.25);
    z.zoomOut();
    z.zoomOut();
    EXPECT_DOUBLE_EQ(z.factor(), 1.0);
    z.zoomOut();
    EXPECT_DOUBLE_EQ(z.factor(), 0.9);

    for (int i = 0; i < 40; ++i)
        z.zoomIn();
    EXPECT_DOUBLE_EQ(z.factor(), ZoomController::kMax);
    for (int i = 0; i < 40; ++i)
        z.zoomOut();
    EXPECT_DOUBLE_EQ(z.factor(), ZoomController::kMin);
}

TEST(ZoomController, ZoomInFromFitWidthUsesEffectiveFactor)
{
    ZoomController z;
    z.setViewport(QSizeF(1000, 1000));
    z.setContentSize(QSizeF(500, 1000));
    z.fitWidth(); // factor 2.0
    z.zoomIn();
    EXPECT_DOUBLE_EQ(z.factor(), 2.5);
}

TEST(ZoomController, SetFactorClampsAndIgnoresGarbage)
{
    ZoomController z;
    z.setFactor(100.0);
    EXPECT_DOUBLE_EQ(z.factor(), ZoomController::kMax);
    z.setFactor(0.001);
    EXPECT_DOUBLE_EQ(z.factor(), ZoomController::kMin);
    z.setFactor(2.0);
    z.setFactor(std::numeric_limits<qreal>::quiet_NaN());
    z.setFactor(std::numeric_limits<qreal>::infinity());
    EXPECT_DOUBLE_EQ(z.factor(), 2.0);
    EXPECT_TRUE(z.isZoomed());

    // Invalid sizes are ignored.
    const qreal scale = z.contentScale();
    z.setViewport(QSizeF(0, 0));
    z.setContentSize(QSizeF(-1, 10));
    z.setViewport(QSizeF(std::numeric_limits<qreal>::quiet_NaN(), 5));
    EXPECT_DOUBLE_EQ(z.contentScale(), scale);
}

TEST(ZoomController, ActualSizeStaysAtHundredPercent)
{
    ZoomController z;
    z.setViewport(QSizeF(800, 600));
    z.setContentSize(QSizeF(612, 792));
    z.actualSize();
    EXPECT_EQ(z.percent(), 100);
    EXPECT_NEAR(z.contentScale(), ZoomController::kActualSizeScale, 1e-9);
    z.setViewport(QSizeF(1600, 1200));
    EXPECT_EQ(z.percent(), 100);
    z.setContentSize(QSizeF(1224, 792));
    EXPECT_EQ(z.percent(), 100);
    z.zoomIn(); // leaves the pinned state
    EXPECT_GT(z.percent(), 100);
}

TEST(ZoomController, ModeStrings)
{
    ZoomController z;
    z.setModeString(QStringLiteral("fitWidth"));
    EXPECT_EQ(z.mode(), ZoomController::Mode::FitWidth);
    z.setModeString(QStringLiteral("100"));
    EXPECT_EQ(z.mode(), ZoomController::Mode::Custom);
    EXPECT_EQ(z.percent(), 100);
    z.setModeString(QStringLiteral("nonsense"));
    EXPECT_EQ(z.mode(), ZoomController::Mode::FitPage);
}

TEST(ZoomController, ChangedSignalOnlyOnRealChanges)
{
    ZoomController z;
    int changed = 0;
    QObject::connect(&z, &ZoomController::changed, [&changed] { ++changed; });
    z.fitPage(); // already fit-page
    EXPECT_EQ(changed, 0);
    z.setFactor(2.0);
    EXPECT_EQ(changed, 1);
    z.setFactor(2.0);
    EXPECT_EQ(changed, 1);
    z.setViewport(QSizeF(1234, 567));
    EXPECT_EQ(changed, 2);
    z.setViewport(QSizeF(1234, 567));
    EXPECT_EQ(changed, 2);
}

// ================================================================ OutlineModel

namespace {

PdfOutlineItem item(const QString& title, int page, std::vector<PdfOutlineItem> children = {})
{
    PdfOutlineItem i;
    i.title = title;
    i.page = page;
    i.children = std::move(children);
    return i;
}

QStringList visibleTitles(const OutlineModel& m)
{
    QStringList out;
    for (int r = 0; r < m.rowCount(); ++r)
        out << m.data(m.index(r), OutlineModel::TitleRole).toString();
    return out;
}

} // namespace

TEST(OutlineModel, FlattensAndToggles)
{
    OutlineModel m;
    EXPECT_TRUE(m.isEmpty());
    std::vector<PdfOutlineItem> items;
    items.push_back(item(QStringLiteral("A"), 0,
                         {item(QStringLiteral("A1"), 1, {item(QStringLiteral("A1a"), 2)}),
                          item(QStringLiteral("A2"), 3)}));
    items.push_back(item(QStringLiteral(" B \n"), 5));
    m.setOutline(std::move(items));

    // Top level expanded, deeper levels collapsed.
    EXPECT_EQ(visibleTitles(m), (QStringList{"A", "A1", "A2", "B"}));
    EXPECT_EQ(m.data(m.index(1), OutlineModel::LevelRole).toInt(), 1);
    EXPECT_TRUE(m.data(m.index(1), OutlineModel::HasChildrenRole).toBool());
    EXPECT_FALSE(m.data(m.index(1), OutlineModel::ExpandedRole).toBool());
    EXPECT_EQ(m.data(m.index(3), OutlineModel::PageRole).toInt(), 5);

    m.toggle(1); // expand A1
    EXPECT_EQ(visibleTitles(m), (QStringList{"A", "A1", "A1a", "A2", "B"}));
    m.toggle(0); // collapse A
    EXPECT_EQ(visibleTitles(m), (QStringList{"A", "B"}));
    m.toggle(0); // expand A again: A1 remembers it was expanded
    EXPECT_EQ(visibleTitles(m), (QStringList{"A", "A1", "A1a", "A2", "B"}));
    m.collapseAll();
    EXPECT_EQ(visibleTitles(m), (QStringList{"A", "B"}));
    m.expandAll();
    EXPECT_EQ(m.rowCount(), 5);

    m.toggle(-1); // ignored
    m.toggle(99);
    m.toggle(4); // leaf: ignored
    EXPECT_EQ(m.rowCount(), 5);
    EXPECT_FALSE(m.data(m.index(99), OutlineModel::TitleRole).isValid());

    const auto roles = m.roleNames();
    EXPECT_EQ(roles.value(OutlineModel::TitleRole), QByteArray("title"));
    EXPECT_EQ(roles.value(OutlineModel::ExpandedRole), QByteArray("expanded"));

    m.clear();
    EXPECT_TRUE(m.isEmpty());
}

TEST(OutlineModel, TitleForPage)
{
    OutlineModel m;
    std::vector<PdfOutlineItem> items;
    items.push_back(item(QStringLiteral("Chapter 1"), 0, {item(QStringLiteral("Section 1.1"), 0),
                                                          item(QStringLiteral("Section 1.2"), 2)}));
    items.push_back(item(QStringLiteral("Unresolved"), -1));
    items.push_back(item(QStringLiteral("Chapter 2"), 4));
    m.setOutline(std::move(items));

    EXPECT_EQ(m.titleForPage(0), QStringLiteral("Section 1.1")); // deepest wins ties
    EXPECT_EQ(m.titleForPage(1), QStringLiteral("Section 1.1"));
    EXPECT_EQ(m.titleForPage(3), QStringLiteral("Section 1.2"));
    EXPECT_EQ(m.titleForPage(4), QStringLiteral("Chapter 2"));
    EXPECT_EQ(m.titleForPage(100), QStringLiteral("Chapter 2"));
    EXPECT_EQ(m.titleForPage(-1), QString());

    OutlineModel empty;
    EXPECT_EQ(empty.titleForPage(3), QString());
}

TEST(OutlineModel, DeepOutlineDoesNotOverflow)
{
    // 5000 nested levels: must neither recurse nor crash.
    PdfOutlineItem root = item(QStringLiteral("L0"), 0);
    PdfOutlineItem* cur = &root;
    for (int i = 1; i < 5000; ++i) {
        cur->children.push_back(item(QStringLiteral("L%1").arg(i), 0));
        cur = &cur->children.back();
    }
    std::vector<PdfOutlineItem> items;
    items.push_back(std::move(root));
    OutlineModel m;
    m.setOutline(std::move(items));
    m.expandAll();
    EXPECT_GT(m.rowCount(), 1);
    EXPECT_LE(m.rowCount(), 64);
}

// ========================================================== SearchResultsModel

namespace {

PdfSearchHit hit(int page, int charIndex)
{
    PdfSearchHit h;
    h.page = page;
    h.charIndex = charIndex;
    h.charCount = 6;
    h.context = QStringLiteral("p%1c%2").arg(page).arg(charIndex);
    h.rects = {QRectF(0.1 * charIndex / 100.0, 0.1, 0.05, 0.02)};
    return h;
}

} // namespace

TEST(SearchResultsModel, KeepsRowsSorted)
{
    SearchResultsModel m;
    EXPECT_EQ(m.firstRowFromPage(0), -1);
    // The engine starts at the current page and wraps: 4, 5, then 1.
    m.append({hit(4, 30), hit(4, 10)});
    m.append({hit(5, 0)});
    m.append({hit(1, 7)});
    m.append({hit(4, 20)}); // interleaved insert
    ASSERT_EQ(m.rowCount(), 5);
    const QList<std::pair<int, int>> expected{{1, 7}, {4, 10}, {4, 20}, {4, 30}, {5, 0}};
    for (int r = 0; r < m.rowCount(); ++r) {
        EXPECT_EQ(m.hit(r).page, expected.at(r).first);
        EXPECT_EQ(m.hit(r).charIndex, expected.at(r).second);
    }
    EXPECT_EQ(m.firstRowFromPage(0), 0);
    EXPECT_EQ(m.firstRowFromPage(2), 1);
    EXPECT_EQ(m.firstRowFromPage(4), 1);
    EXPECT_EQ(m.firstRowFromPage(5), 4);
    EXPECT_EQ(m.firstRowFromPage(6), 0); // wraps
    EXPECT_EQ(m.rectsForPage(4).size(), 3);
    EXPECT_TRUE(m.rectsForPage(3).isEmpty());

    EXPECT_EQ(m.data(m.index(0), SearchResultsModel::PageRole).toInt(), 1);
    EXPECT_EQ(m.data(m.index(0), SearchResultsModel::ContextRole).toString(), QStringLiteral("p1c7"));
    EXPECT_EQ(m.data(m.index(0), SearchResultsModel::RectsRole).toList().size(), 1);
    EXPECT_EQ(m.roleNames().value(SearchResultsModel::CharIndexRole), QByteArray("charIndex"));

    m.clear();
    EXPECT_EQ(m.rowCount(), 0);
}
