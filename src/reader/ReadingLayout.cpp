#include "ReadingLayout.h"

#include <algorithm>

namespace flipx {

// ----------------------------------------------------------------- strings

QString toString(LayoutMode mode)
{
    switch (mode) {
    case LayoutMode::Single: return QStringLiteral("single");
    case LayoutMode::Double: return QStringLiteral("double");
    case LayoutMode::Continuous: return QStringLiteral("continuous");
    }
    return QStringLiteral("double");
}

LayoutMode layoutModeFromString(const QString& s, LayoutMode fallback)
{
    const QString v = s.trimmed().toLower();
    if (v == QLatin1String("single"))
        return LayoutMode::Single;
    if (v == QLatin1String("double"))
        return LayoutMode::Double;
    if (v == QLatin1String("continuous"))
        return LayoutMode::Continuous;
    return fallback;
}

QString toString(CoverMode mode)
{
    switch (mode) {
    case CoverMode::Auto: return QStringLiteral("auto");
    case CoverMode::CoverAlone: return QStringLiteral("coverAlone");
    case CoverMode::NoCover: return QStringLiteral("noCover");
    }
    return QStringLiteral("auto");
}

CoverMode coverModeFromString(const QString& s, CoverMode fallback)
{
    const QString v = s.trimmed().toLower();
    if (v == QLatin1String("auto"))
        return CoverMode::Auto;
    if (v == QLatin1String("coveralone") || v == QLatin1String("cover"))
        return CoverMode::CoverAlone;
    if (v == QLatin1String("nocover") || v == QLatin1String("none"))
        return CoverMode::NoCover;
    return fallback;
}

// ----------------------------------------------------------- ReadingLayout

namespace {

int highestPage(const Spread& s)
{
    return std::max(s.first, s.second);
}

} // namespace

ReadingLayout::ReadingLayout(LayoutMode mode, int pageCount, CoverMode cover, bool firstPageIsPortrait)
    : m_mode(mode), m_pageCount(pageCount < 0 ? 0 : pageCount), m_cover(cover), m_firstPortrait(firstPageIsPortrait)
{
}

bool ReadingLayout::coverAlone() const
{
    switch (m_cover) {
    case CoverMode::CoverAlone: return true;
    case CoverMode::NoCover: return false;
    case CoverMode::Auto: return m_pageCount >= 3 && m_firstPortrait;
    }
    return false;
}

Spread ReadingLayout::spreadForPage(int page) const
{
    if (m_pageCount <= 0)
        return {};
    page = std::clamp(page, 0, m_pageCount - 1);
    if (!isDouble())
        return Spread{page, -1};

    int left = 0;
    if (coverAlone()) {
        if (page == 0)
            return Spread{-1, 0};
        left = (page % 2 == 1) ? page : page - 1; // (1,2), (3,4) ...
    } else {
        left = page - (page % 2); // (0,1), (2,3) ...
    }
    const int right = left + 1 < m_pageCount ? left + 1 : -1;
    return Spread{left, right};
}

int ReadingLayout::spreadCount() const
{
    if (m_pageCount <= 0)
        return 0;
    if (!isDouble())
        return m_pageCount;
    if (coverAlone())
        return 1 + m_pageCount / 2; // cover + ceil((n-1)/2)
    return (m_pageCount + 1) / 2;
}

int ReadingLayout::spreadIndex(const Spread& spread) const
{
    if (m_pageCount <= 0)
        return -1;
    // Use the lowest page of the spread that lies inside the document.
    int page = -1;
    for (int p : {spread.first, spread.second}) {
        if (p >= 0 && p < m_pageCount && (page < 0 || p < page))
            page = p;
    }
    if (page < 0)
        return -1;
    if (!isDouble())
        return page;
    if (coverAlone())
        return page == 0 ? 0 : (page + 1) / 2;
    return page / 2;
}

Spread ReadingLayout::spreadAt(int index) const
{
    if (index < 0 || index >= spreadCount())
        return {};
    if (!isDouble())
        return Spread{index, -1};
    if (coverAlone())
        return index == 0 ? spreadForPage(0) : spreadForPage(2 * index - 1);
    return spreadForPage(2 * index);
}

std::optional<Spread> ReadingLayout::next(const Spread& from) const
{
    if (m_pageCount <= 0)
        return std::nullopt;
    const int high = highestPage(from);
    if (high < 0)
        return first();
    if (high >= m_pageCount - 1)
        return std::nullopt;
    // The spread after the one holding the highest page of `from` (robust
    // against spreads produced by a different layout).
    const int idx = spreadIndex(spreadForPage(high));
    if (idx < 0 || idx + 1 >= spreadCount())
        return std::nullopt;
    return spreadAt(idx + 1);
}

std::optional<Spread> ReadingLayout::previous(const Spread& from) const
{
    if (m_pageCount <= 0)
        return std::nullopt;
    const int low = from.lowest();
    if (low < 0)
        return std::nullopt;
    if (low >= m_pageCount)
        return last();
    const int idx = spreadIndex(spreadForPage(low));
    if (idx <= 0)
        return std::nullopt;
    return spreadAt(idx - 1);
}

Spread ReadingLayout::first() const
{
    return spreadAt(0);
}

Spread ReadingLayout::last() const
{
    return spreadAt(spreadCount() - 1);
}

} // namespace flipx
