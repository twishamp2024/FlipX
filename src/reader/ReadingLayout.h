#pragma once

#include "animation/TurnTypes.h"

#include <QList>
#include <QObject>
#include <QString>

#include <optional>

namespace flipx {

namespace layout {
Q_NAMESPACE
enum class Mode { Single, Double, Continuous };
Q_ENUM_NS(Mode)

// Double-page treatment of page 0.
//   CoverAlone: page 0 on the right by itself, then (1,2), (3,4) ...
//   NoCover   : (0,1), (2,3) ...
//   Auto      : CoverAlone when the document has >= 3 pages and page 0 is
//               portrait (taller than wide); otherwise NoCover. FlipX never
//               assumes every PDF has a cover.
enum class CoverMode { Auto, CoverAlone, NoCover };
Q_ENUM_NS(CoverMode)
} // namespace layout

using LayoutMode = layout::Mode;
using CoverMode = layout::CoverMode;

QString toString(LayoutMode mode);       // "single" | "double" | "continuous"
LayoutMode layoutModeFromString(const QString& s, LayoutMode fallback = LayoutMode::Double);
QString toString(CoverMode mode);        // "auto" | "coverAlone" | "noCover"
CoverMode coverModeFromString(const QString& s, CoverMode fallback = CoverMode::Auto);

// Pure spread arithmetic for all layouts (no Qt object, fully unit-tested).
// Continuous mode behaves like Single for spread purposes.
class ReadingLayout {
public:
    ReadingLayout() = default;
    ReadingLayout(LayoutMode mode, int pageCount, CoverMode cover = CoverMode::Auto,
                  bool firstPageIsPortrait = true);

    void setMode(LayoutMode mode) { m_mode = mode; }
    LayoutMode mode() const { return m_mode; }
    void setPageCount(int count) { m_pageCount = count < 0 ? 0 : count; }
    int pageCount() const { return m_pageCount; }
    void setCoverMode(CoverMode cover) { m_cover = cover; }
    CoverMode coverMode() const { return m_cover; }
    void setFirstPageIsPortrait(bool portrait) { m_firstPortrait = portrait; }

    bool isDouble() const { return m_mode == LayoutMode::Double; }
    // Resolved cover behaviour (Auto decided).
    bool coverAlone() const;

    // Spread containing `page` (page clamped into range). Empty if no pages.
    Spread spreadForPage(int page) const;
    std::optional<Spread> next(const Spread& from) const;
    std::optional<Spread> previous(const Spread& from) const;
    Spread first() const;
    Spread last() const;
    int spreadCount() const;
    int spreadIndex(const Spread& spread) const; // 0-based, -1 if invalid
    Spread spreadAt(int index) const;
    // The page to treat as "current" for a spread (lowest valid page).
    static int anchorPage(const Spread& spread) { return spread.lowest(); }

private:
    LayoutMode m_mode = LayoutMode::Double;
    int m_pageCount = 0;
    CoverMode m_cover = CoverMode::Auto;
    bool m_firstPortrait = true;
};

} // namespace flipx
