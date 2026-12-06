#include "NavigationController.h"

#include <algorithm>

namespace flipx {

namespace {
constexpr std::size_t kMaxHistory = 100;
} // namespace

NavigationController::NavigationController(QObject* parent) : QObject(parent) {}

void NavigationController::reset(int pageCount, int startPage)
{
    const int oldCount = m_layout.pageCount();
    m_layout.setPageCount(pageCount);
    const bool hadHistory = !m_back.empty() || !m_forward.empty();
    m_back.clear();
    m_forward.clear();

    const int count = m_layout.pageCount();
    m_current = count > 0 ? ReadingLayout::anchorPage(m_layout.spreadForPage(startPage)) : 0;

    if (oldCount != count)
        emit pageCountChanged();
    if (hadHistory)
        emit historyChanged();
    // Always notify: the spread (and canGoNext/canGoPrevious) may differ even
    // when the page number happens to be the same as before.
    emit currentPageChanged(m_current);
}

void NavigationController::setLayoutMode(LayoutMode mode)
{
    if (m_layout.mode() == mode)
        return;
    m_layout.setMode(mode);
    if (m_layout.pageCount() > 0)
        m_current = ReadingLayout::anchorPage(m_layout.spreadForPage(m_current));
    emit currentPageChanged(m_current);
}

void NavigationController::setCoverMode(CoverMode mode)
{
    m_layout.setCoverMode(mode);
    if (m_layout.pageCount() > 0)
        m_current = ReadingLayout::anchorPage(m_layout.spreadForPage(m_current));
    emit currentPageChanged(m_current);
}

bool NavigationController::canGoNext() const
{
    if (m_layout.pageCount() <= 0)
        return false;
    return m_layout.next(currentSpread()).has_value();
}

bool NavigationController::canGoPrevious() const
{
    if (m_layout.pageCount() <= 0)
        return false;
    return m_layout.previous(currentSpread()).has_value();
}

bool NavigationController::next()
{
    if (m_layout.pageCount() <= 0)
        return false;
    const auto s = m_layout.next(currentSpread());
    if (!s)
        return false;
    setCurrent(ReadingLayout::anchorPage(*s));
    return true;
}

bool NavigationController::previous()
{
    if (m_layout.pageCount() <= 0)
        return false;
    const auto s = m_layout.previous(currentSpread());
    if (!s)
        return false;
    setCurrent(ReadingLayout::anchorPage(*s));
    return true;
}

bool NavigationController::first()
{
    if (m_layout.pageCount() <= 0)
        return false;
    const int target = ReadingLayout::anchorPage(m_layout.first());
    if (target == m_current)
        return false;
    setCurrent(target);
    return true;
}

bool NavigationController::last()
{
    if (m_layout.pageCount() <= 0)
        return false;
    const int target = ReadingLayout::anchorPage(m_layout.last());
    if (target == m_current)
        return false;
    setCurrent(target);
    return true;
}

bool NavigationController::goToPage(int page, bool recordHistory)
{
    const int count = m_layout.pageCount();
    if (count <= 0 || page < 0 || page >= count)
        return false;
    const int target = ReadingLayout::anchorPage(m_layout.spreadForPage(page));
    if (target == m_current)
        return true; // already visible; nothing to record

    if (recordHistory) {
        m_back.push_back(m_current);
        if (m_back.size() > kMaxHistory)
            m_back.erase(m_back.begin(), m_back.begin() + std::ptrdiff_t(m_back.size() - kMaxHistory));
        m_forward.clear();
        emit historyChanged();
    }
    setCurrent(target);
    return true;
}

void NavigationController::setCurrentPageExact(int page)
{
    const int count = m_layout.pageCount();
    if (count <= 0)
        return;
    setCurrent(std::clamp(page, 0, count - 1));
}

bool NavigationController::goBack()
{
    const int count = m_layout.pageCount();
    while (!m_back.empty()) {
        const int target = m_back.back();
        m_back.pop_back();
        if (target < 0 || target >= count)
            continue; // stale entry (should not happen after reset)
        m_forward.push_back(m_current);
        if (m_forward.size() > kMaxHistory)
            m_forward.erase(m_forward.begin());
        emit historyChanged();
        setCurrent(ReadingLayout::anchorPage(m_layout.spreadForPage(target)));
        return true;
    }
    return false;
}

bool NavigationController::goForward()
{
    const int count = m_layout.pageCount();
    while (!m_forward.empty()) {
        const int target = m_forward.back();
        m_forward.pop_back();
        if (target < 0 || target >= count)
            continue;
        m_back.push_back(m_current);
        if (m_back.size() > kMaxHistory)
            m_back.erase(m_back.begin());
        emit historyChanged();
        setCurrent(ReadingLayout::anchorPage(m_layout.spreadForPage(target)));
        return true;
    }
    return false;
}

void NavigationController::setCurrent(int page)
{
    if (page == m_current)
        return;
    m_current = page;
    emit currentPageChanged(m_current);
}

} // namespace flipx
