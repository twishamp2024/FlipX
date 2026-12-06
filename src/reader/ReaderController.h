#pragma once

#include "NavigationController.h"
#include "PageManager.h"
#include "ReaderModels.h"
#include "ZoomController.h"

#include "animation/AnimationController.h"
#include "core/AppSettings.h"
#include "pdf/PdfSearchEngine.h"

#include <QFutureWatcher>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

namespace flipx {

class DocumentRegistry;

// ===========================================================================
// ReaderController — the reading session, exposed to QML as singleton `Reader`.
// ===========================================================================
// Owns the open document and coordinates navigation, layout, zoom, page
// rendering (PageManager), the page-turn controller, search, bookmarks,
// selection and persistence of the reading position.
//
// Page numbers in this API are 0-based; QML adds 1 for display.
//
// Opening is asynchronous: open()/openDocument() set `loading`, parse the
// file on a worker thread and then emit documentOpened() or openFailed().
// Encrypted files emit passwordRequested(); the UI calls submitPassword().
//
// Turning: next()/previous() animate through the AnimationController when
// smooth animation is enabled and the view reports curl support
// (setCurlAvailable(true)); otherwise they navigate instantly. currentPage
// changes when a turn *completes*.
//
// Persistence: the reading position, layout, zoom, cover mode and rotation
// are saved (debounced ~1 s, and immediately on close) for documents that
// belong to the library. External links are never opened by the reader; it
// emits externalLinkRequested(uri) and the UI asks the user first.
// ===========================================================================
class ReaderController : public QObject {
    Q_OBJECT
    // document state
    Q_PROPERTY(bool documentOpen READ documentOpen NOTIFY documentChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged)
    Q_PROPERTY(QString title READ title NOTIFY documentChanged)
    Q_PROPERTY(QString author READ author NOTIFY documentChanged)
    Q_PROPERTY(QString filePath READ filePath NOTIFY documentChanged)
    Q_PROPERTY(qint64 libraryId READ libraryId NOTIFY documentChanged)
    Q_PROPERTY(QVariantMap metadata READ metadata NOTIFY documentChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY documentChanged)
    Q_PROPERTY(QString imageUrlBase READ imageUrlBase NOTIFY imageUrlBaseChanged) // "image://flipx/<id>/"

    // position
    Q_PROPERTY(int currentPage READ currentPage NOTIFY currentPageChanged)
    Q_PROPERTY(int firstVisiblePage READ firstVisiblePage NOTIFY currentPageChanged)
    Q_PROPERTY(int secondVisiblePage READ secondVisiblePage NOTIFY currentPageChanged)
    Q_PROPERTY(qreal progress READ progress NOTIFY currentPageChanged)
    Q_PROPERTY(bool canGoNext READ canGoNext NOTIFY currentPageChanged)
    Q_PROPERTY(bool canGoPrevious READ canGoPrevious NOTIFY currentPageChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged)

    // view
    Q_PROPERTY(QString layoutMode READ layoutMode WRITE setLayoutMode NOTIFY layoutModeChanged) // "single"|"double"|"continuous"
    Q_PROPERTY(QString coverMode READ coverMode WRITE setCoverMode NOTIFY coverModeChanged)
    Q_PROPERTY(int rotation READ rotation NOTIFY rotationChanged) // quarter turns
    Q_PROPERTY(bool curlAvailable READ curlAvailable WRITE setCurlAvailable NOTIFY animationModeChanged)
    Q_PROPERTY(bool animationsEnabled READ animationsEnabled NOTIFY animationModeChanged)

    // sub-objects
    Q_PROPERTY(flipx::AnimationController* animation READ animation CONSTANT)
    Q_PROPERTY(flipx::PageImageSource* pageSource READ pageSource CONSTANT)
    Q_PROPERTY(flipx::ZoomController* zoom READ zoom CONSTANT)
    Q_PROPERTY(flipx::OutlineModel* outline READ outline CONSTANT)
    Q_PROPERTY(flipx::SearchResultsModel* searchResults READ searchResults CONSTANT)
    Q_PROPERTY(flipx::BookmarkModel* bookmarks READ bookmarks CONSTANT)

    // search
    Q_PROPERTY(QString searchQuery READ searchQuery NOTIFY searchStateChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchStateChanged)
    Q_PROPERTY(qreal searchProgress READ searchProgress NOTIFY searchStateChanged)
    Q_PROPERTY(int currentSearchIndex READ currentSearchIndex NOTIFY searchStateChanged)
    Q_PROPERTY(int highlightRevision READ highlightRevision NOTIFY highlightsChanged)

    // bookmarks / selection
    Q_PROPERTY(bool currentPageBookmarked READ currentPageBookmarked NOTIFY bookmarkStateChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedText READ selectedText NOTIFY selectionChanged)
    Q_PROPERTY(int selectionRevision READ selectionRevision NOTIFY selectionChanged)

public:
    struct Dependencies {
        AppSettings* settings = nullptr;
        PdfRenderer* renderer = nullptr;
        PageTextureCache* cache = nullptr;
        DocumentRegistry* registry = nullptr;
        LibraryRepository* library = nullptr;          // may be null (no persistence)
        ReadingHistoryRepository* history = nullptr;   // may be null
        BookmarkRepository* bookmarks = nullptr;       // may be null
    };

    explicit ReaderController(const Dependencies& deps, QObject* parent = nullptr);
    ~ReaderController() override;

    // ---- open / close ----
    Q_INVOKABLE void open(const QUrl& fileUrl);        // file:// URL or local path in a URL
    Q_INVOKABLE void openPath(const QString& path);
    Q_INVOKABLE void openDocument(qint64 libraryId);   // library entry
    Q_INVOKABLE void submitPassword(const QString& password);
    Q_INVOKABLE void cancelPassword();
    Q_INVOKABLE void close();
    // Blocks until a pending open finished (tests only).
    bool waitForOpen(int timeoutMs);

    // ---- navigation ----
    Q_INVOKABLE bool next();
    Q_INVOKABLE bool previous();
    Q_INVOKABLE bool first();
    Q_INVOKABLE bool last();
    Q_INVOKABLE bool goToPage(int page, bool recordHistory = true);
    Q_INVOKABLE bool goBack();
    Q_INVOKABLE bool goForward();
    // Continuous view reports the page at the viewport centre.
    Q_INVOKABLE void setContinuousPage(int page);

    // ---- view ----
    Q_INVOKABLE void toggleDoublePage();
    Q_INVOKABLE void rotateClockwise();
    Q_INVOKABLE void rotateCounterClockwise();
    Q_INVOKABLE qreal pageAspect(int page) const;      // height / width as displayed
    Q_INVOKABLE QSizeF pageSizePoints(int page) const;  // as displayed
    Q_INVOKABLE QString thumbnailUrl(int page, int width) const;
    // Size the book view needs at zoom factor 1 for the current spread
    // (points); QML feeds the viewport into zoom.
    Q_INVOKABLE QSizeF spreadSizePoints() const;

    // ---- search ----
    Q_INVOKABLE void search(const QString& query, bool matchCase = false, bool wholeWord = false);
    Q_INVOKABLE void clearSearch();
    Q_INVOKABLE void nextResult();
    Q_INVOKABLE void previousResult();
    Q_INVOKABLE void goToResult(int row);
    // QVariantList of QRectF (normalized) to highlight on `page`; the current
    // result (if on this page) is returned separately by currentResultRects().
    Q_INVOKABLE QVariantList searchHighlights(int page) const;
    Q_INVOKABLE QVariantList currentResultRects(int page) const;

    // ---- bookmarks ----
    Q_INVOKABLE void toggleBookmark();               // current page
    Q_INVOKABLE qint64 addBookmark(int page, const QString& title = {});
    Q_INVOKABLE bool removeBookmark(qint64 bookmarkId);
    Q_INVOKABLE bool renameBookmark(qint64 bookmarkId, const QString& title);
    Q_INVOKABLE bool isBookmarked(int page) const;

    // ---- links ----
    // QVariantList of maps {x, y, width, height (normalized), external (bool),
    // targetPage (int), uri (string)}.
    Q_INVOKABLE QVariantList links(int page) const;
    Q_INVOKABLE void activateLink(int page, int linkIndex);

    // ---- text selection ----
    Q_INVOKABLE void beginSelection(int page, QPointF normalizedPos);
    Q_INVOKABLE void updateSelection(int page, QPointF normalizedPos);
    Q_INVOKABLE void selectAllOnPage(int page);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE QVariantList selectionRects(int page) const; // normalized QRectF list
    Q_INVOKABLE bool copySelection();                        // to the clipboard

    // ---- getters ----
    bool documentOpen() const { return bool(m_document); }
    bool loading() const { return m_loading; }
    QString errorMessage() const { return m_error; }
    QString title() const;
    QString author() const;
    QString filePath() const;
    qint64 libraryId() const { return m_libraryId; }
    QVariantMap metadata() const;
    int pageCount() const;
    QString imageUrlBase() const;
    quint64 registryId() const { return m_registryId; }

    int currentPage() const;
    int firstVisiblePage() const;
    int secondVisiblePage() const;
    qreal progress() const;
    bool canGoNext() const;
    bool canGoPrevious() const;
    bool canGoBack() const;
    bool canGoForward() const;

    QString layoutMode() const;
    void setLayoutMode(const QString& mode);
    QString coverMode() const;
    void setCoverMode(const QString& mode);
    int rotation() const;
    bool curlAvailable() const { return m_curlAvailable; }
    void setCurlAvailable(bool available);
    bool animationsEnabled() const;

    AnimationController* animation() const { return m_animation; }
    PageImageSource* pageSource() const { return m_pages; }
    ZoomController* zoom() const { return m_zoom; }
    OutlineModel* outline() const { return m_outline; }
    SearchResultsModel* searchResults() const { return m_searchResults; }
    BookmarkModel* bookmarks() const { return m_bookmarks; }
    NavigationController* navigation() const { return m_navigation; }

    QString searchQuery() const { return m_searchQuery; }
    bool searching() const;
    qreal searchProgress() const { return m_searchProgress; }
    int currentSearchIndex() const { return m_currentSearchIndex; }
    int highlightRevision() const { return m_highlightRevision; }

    bool currentPageBookmarked() const;
    bool hasSelection() const;
    QString selectedText() const;
    int selectionRevision() const { return m_selectionRevision; }

    // Saves the reading position now (also called on close and app exit).
    void saveProgress();

signals:
    void documentChanged();
    void loadingChanged();
    void errorMessageChanged();
    void imageUrlBaseChanged();
    void currentPageChanged();
    void historyChanged();
    void layoutModeChanged();
    void coverModeChanged();
    void rotationChanged();
    void animationModeChanged();
    void searchStateChanged();
    void highlightsChanged();
    void bookmarkStateChanged();
    void selectionChanged();

    void documentOpened();
    void documentClosed();
    void openFailed(const QString& message);
    void passwordRequested(bool previousAttemptWrong);
    void externalLinkRequested(const QString& uri);
    // Continuous view should scroll to make `page` visible.
    void scrollToPageRequested(int page);
    // Reading position persisted for a library document (library refreshes progress).
    void progressSaved(qint64 libraryId, int currentPage, int pageCount);
    // Brief UI notice ("Bookmark added", "Copied" ...).
    void notify(const QString& message);

private:
    struct OpenResult;
    void startOpen(const QString& path, const QString& password, qint64 libraryId);
    void finishOpen();
    void applyDocument(PdfDocumentPtr doc, qint64 libraryId, std::vector<PdfOutlineItem> outline);
    void restorePosition();
    void onNavigationChanged();
    void onTurnCompleted(TurnDirection direction, const Spread& spread);
    void syncAnimationSpread();
    void updateAnimationMode();
    void updateVisiblePages();
    void scheduleSave();
    void setLoading(bool on);
    void setError(const QString& message);
    void failOpen(const QString& message);
    void setRotationInternal(int quarterTurns);
    bool isPageVisible(int page) const;
    void teardownDocument(bool emitSignals);
    void updateZoomContent();
    void updateFirstPagePortrait();
    QList<int> visiblePageList() const;
    void resetSearchState();
    void restartSearch(bool keepPosition);
    void setCurrentSearchRow(int row, bool navigate);
    int rowOfCurrentHit() const;
    void onSearchHits(quint64 searchId, const QList<PdfSearchHit>& hits);
    QString defaultBookmarkTitle(int page) const;
    const QList<PdfLink>& cachedLinks(int page) const;
    void bumpSelection();
    bool selectionRange(int* start, int* count) const;

    Dependencies m_deps;
    // Fallbacks when a dependency was not supplied (keeps the controller usable).
    std::unique_ptr<ISettingsStore> m_ownedStore;
    std::unique_ptr<PageTextureCache> m_ownedCache;
    std::unique_ptr<DocumentRegistry> m_ownedRegistry;
    quint64 m_openGeneration = 0;
    bool m_animationsEnabled = false;
    SearchFlags m_searchFlags;
    int m_currentHitPage = -1;
    int m_currentHitChar = -1;
    bool m_searchKeepPosition = false;
    mutable QHash<int, QList<PdfLink>> m_linkCache;
    mutable QString m_selectedTextCache;
    mutable bool m_selectedTextValid = false;
    NavigationController* m_navigation;
    ZoomController* m_zoom;
    AnimationController* m_animation;
    PageManager* m_pages;
    OutlineModel* m_outline;
    SearchResultsModel* m_searchResults;
    BookmarkModel* m_bookmarks;
    PdfSearchEngine* m_search;

    PdfDocumentPtr m_document;
    quint64 m_registryId = 0;
    quint64 m_renderDocId = 0;
    qint64 m_libraryId = -1;
    PdfMetadata m_metadata;
    int m_rotation = 0;
    CoverMode m_coverMode = CoverMode::Auto;
    bool m_loading = false;
    QString m_error;
    bool m_curlAvailable = true;
    bool m_applyingTurn = false;

    // pending open
    QString m_pendingPath;
    qint64 m_pendingLibraryId = -1;
    QFutureWatcher<void>* m_openWatcher = nullptr;
    std::shared_ptr<OpenResult> m_openResult;

    // search
    QString m_searchQuery;
    qreal m_searchProgress = 0;
    int m_currentSearchIndex = -1;
    int m_highlightRevision = 0;
    quint64 m_searchId = 0;

    // selection
    int m_selPage = -1;
    int m_selAnchor = -1;
    int m_selFocus = -1;
    int m_selectionRevision = 0;

    QTimer m_saveTimer;
};

} // namespace flipx
