#pragma once

#include "ReadingLayout.h"

#include <QObject>

#include <vector>

namespace flipx {

// Tracks the current page within the document and the active layout, and
// keeps a back/forward history for jumps (links, outline, search results).
// Page indices are 0-based. Navigation never goes out of range; requests at
// the boundaries are ignored and return false.
class NavigationController : public QObject {
    Q_OBJECT
    Q_PROPERTY(int currentPage READ currentPage NOTIFY currentPageChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY pageCountChanged)
    Q_PROPERTY(bool canGoNext READ canGoNext NOTIFY currentPageChanged)
    Q_PROPERTY(bool canGoPrevious READ canGoPrevious NOTIFY currentPageChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged)

public:
    explicit NavigationController(QObject* parent = nullptr);

    void reset(int pageCount, int startPage = 0);
    ReadingLayout& layout() { return m_layout; }
    const ReadingLayout& layout() const { return m_layout; }
    // Re-anchors the current page to the start of its spread under the new layout.
    void setLayoutMode(LayoutMode mode);
    void setCoverMode(CoverMode mode);

    int currentPage() const { return m_current; }
    int pageCount() const { return m_layout.pageCount(); }
    Spread currentSpread() const { return m_layout.spreadForPage(m_current); }

    bool canGoNext() const;
    bool canGoPrevious() const;
    bool next();
    bool previous();
    bool first();
    bool last();
    // `recordHistory` pushes the old position for goBack().
    bool goToPage(int page, bool recordHistory = false);
    // Sets the page without spread re-anchoring (continuous scrolling).
    void setCurrentPageExact(int page);

    bool canGoBack() const { return !m_back.empty(); }
    bool canGoForward() const { return !m_forward.empty(); }
    bool goBack();
    bool goForward();

signals:
    void currentPageChanged(int page);
    void pageCountChanged();
    void historyChanged();

private:
    void setCurrent(int page);

    ReadingLayout m_layout;
    int m_current = 0;
    std::vector<int> m_back;
    std::vector<int> m_forward;
};

} // namespace flipx
