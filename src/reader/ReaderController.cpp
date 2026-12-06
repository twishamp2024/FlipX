#include "ReaderController.h"

#include "PdfImageProvider.h"

#include "core/Logger.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QThread>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>

namespace flipx {

struct ReaderController::OpenResult {
    PdfDocumentPtr document;
    std::vector<PdfOutlineItem> outline;
    Error error;
    bool ok = false;
};

namespace {

// Render-cache identities for PageManager are kept disjoint from registry ids
// (used by the image provider) so that the two never coalesce or cancel each
// other's render jobs.
constexpr quint64 kRenderDocIdBase = quint64(1) << 62;
std::atomic<quint64> g_renderDocCounter{1};

quint64 nextRenderDocId()
{
    return kRenderDocIdBase | g_renderDocCounter.fetch_add(1, std::memory_order_relaxed);
}

constexpr qreal kDefaultAspect = 1.4142;
constexpr int kMaxHintWidth = 4096;

QVariantList rectsToVariant(const QList<QRectF>& rects)
{
    QVariantList out;
    out.reserve(rects.size());
    for (const QRectF& r : rects)
        out.append(QVariant::fromValue(r));
    return out;
}

int normalizeRotation(int quarterTurns)
{
    return ((quarterTurns % 4) + 4) % 4;
}

} // namespace

// =================================================================== setup

ReaderController::ReaderController(const Dependencies& deps, QObject* parent) : QObject(parent), m_deps(deps)
{
    if (!m_deps.settings) {
        qCWarning(lcReader) << "ReaderController created without settings; using in-memory defaults";
        m_ownedStore = std::make_unique<InMemorySettingsStore>();
        m_deps.settings = new AppSettings(m_ownedStore.get(), this);
    }
    if (!m_deps.renderer) {
        qCWarning(lcReader) << "ReaderController created without a renderer; creating a private one";
        m_deps.renderer = new PdfRenderer(this);
    }
    if (!m_deps.cache) {
        m_ownedCache = std::make_unique<PageTextureCache>();
        m_deps.cache = m_ownedCache.get();
    }
    if (!m_deps.registry) {
        m_ownedRegistry = std::make_unique<DocumentRegistry>();
        m_deps.registry = m_ownedRegistry.get();
    }

    m_navigation = new NavigationController(this);
    m_zoom = new ZoomController(this);
    m_animation = new AnimationController(this);
    m_pages = new PageManager(m_deps.renderer, m_deps.cache, this);
    m_outline = new OutlineModel(this);
    m_searchResults = new SearchResultsModel(this);
    m_bookmarks = new BookmarkModel(m_deps.bookmarks, this);
    m_search = new PdfSearchEngine(this);

    AppSettings* settings = m_deps.settings;

    // ---- page turning ----
    m_animation->setSpreadResolver([this](const Spread& from, TurnDirection direction) -> std::optional<Spread> {
        const ReadingLayout& layout = m_navigation->layout();
        return direction == TurnDirection::Forward ? layout.next(from) : layout.previous(from);
    });
    m_animation->setSpeed(settings->animationSpeed());
    m_animation->setTurnThreshold(settings->turnThreshold());
    connect(m_animation, &AnimationController::turnCompleted, this, &ReaderController::onTurnCompleted);
    connect(settings, &AppSettings::animationSpeedChanged, this,
            [this] { m_animation->setSpeed(m_deps.settings->animationSpeed()); });
    connect(settings, &AppSettings::turnThresholdChanged, this,
            [this] { m_animation->setTurnThreshold(m_deps.settings->turnThreshold()); });
    connect(settings, &AppSettings::smoothAnimationChanged, this, &ReaderController::updateAnimationMode);

    // ---- rendering ----
    m_pages->setPrefetchEnabled(settings->backgroundPrerender());
    connect(settings, &AppSettings::backgroundPrerenderChanged, this, [this] {
        m_pages->setPrefetchEnabled(m_deps.settings->backgroundPrerender());
        updateVisiblePages();
    });
    connect(settings, &AppSettings::prerenderDistanceChanged, this, &ReaderController::updateVisiblePages);

    // ---- navigation / zoom / bookmarks ----
    connect(m_navigation, &NavigationController::currentPageChanged, this, &ReaderController::onNavigationChanged);
    connect(m_navigation, &NavigationController::historyChanged, this, &ReaderController::historyChanged);
    connect(m_zoom, &ZoomController::changed, this, [this] {
        updateVisiblePages();
        scheduleSave();
    });
    connect(m_bookmarks, &BookmarkModel::bookmarksChanged, this, &ReaderController::bookmarkStateChanged);

    // ---- search ----
    connect(m_search, &PdfSearchEngine::started, this, [this](quint64 id, const QString& query) {
        if (!m_searchQuery.isEmpty() && query == m_searchQuery && id == m_search->currentSearchId())
            m_searchId = id;
        emit searchStateChanged();
    });
    connect(m_search, &PdfSearchEngine::hitsFound, this, &ReaderController::onSearchHits);
    connect(m_search, &PdfSearchEngine::progress, this, [this](quint64 id, int done, int total) {
        if (id != m_searchId || m_searchQuery.isEmpty())
            return;
        m_searchProgress = total > 0 ? std::clamp(qreal(done) / total, 0.0, 1.0) : 1.0;
        emit searchStateChanged();
    });
    connect(m_search, &PdfSearchEngine::finished, this, [this](quint64 id, int totalHits, bool cancelled) {
        if (id != m_searchId || m_searchQuery.isEmpty())
            return;
        if (!cancelled)
            m_searchProgress = 1.0;
        if (m_currentSearchIndex < 0 && m_searchResults->rowCount() > 0)
            setCurrentSearchRow(m_searchResults->firstRowFromPage(currentPage()), false);
        m_searchKeepPosition = false;
        emit searchStateChanged();
        if (!cancelled && totalHits == 0)
            emit notify(tr("No results for \u201C%1\u201D").arg(m_searchQuery));
    });

    // ---- persistence ----
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(1000);
    connect(&m_saveTimer, &QTimer::timeout, this, &ReaderController::saveProgress);

    m_animationsEnabled = animationsEnabled();
    m_animation->setInstant(!m_animationsEnabled);
}

ReaderController::~ReaderController()
{
    m_saveTimer.stop();
    saveProgress();
    ++m_openGeneration; // a still-running open is discarded
    m_search->cancel();
    m_animation->abort();

    // Drop this session's renders from the (possibly shared) cache, then
    // delete the PageManager now: it uses the cache in its destructor and the
    // fallback cache is a member that dies before QObject children.
    if (const quint64 renderId = m_pages->documentId(); renderId != 0) {
        if (m_deps.renderer)
            m_deps.renderer->cancelDocument(renderId);
        m_deps.cache->setPinned(renderId, {});
        m_deps.cache->removeDocument(renderId);
    }
    delete m_pages;
    m_pages = nullptr;

    if (m_registryId != 0) {
        if (m_deps.renderer)
            m_deps.renderer->cancelDocument(m_registryId);
        m_deps.cache->removeDocument(m_registryId);
        m_deps.registry->remove(m_registryId);
    }
}

// =============================================================== open/close

void ReaderController::open(const QUrl& fileUrl)
{
    if (fileUrl.isEmpty()) {
        failOpen(tr("No file was selected."));
        return;
    }
    if (fileUrl.isLocalFile()) {
        openPath(fileUrl.toLocalFile());
        return;
    }
    // A plain path stored in a URL ("C:/books/a.pdf" parses with scheme "c").
    if (fileUrl.scheme().size() <= 1) {
        openPath(fileUrl.toString(QUrl::PreferLocalFile));
        return;
    }
    failOpen(tr("Only local files can be opened (%1).").arg(fileUrl.scheme()));
}

void ReaderController::openPath(const QString& path)
{
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty()) {
        failOpen(tr("No file was selected."));
        return;
    }
    const QFileInfo info(trimmed);
    if (!info.exists() || !info.isFile()) {
        failOpen(tr("\u201C%1\u201D could not be found. It may have been moved or deleted.").arg(info.fileName()));
        return;
    }
    const QString absolute = QDir::cleanPath(info.absoluteFilePath());

    qint64 libraryId = -1;
    if (m_deps.library) {
        auto record = m_deps.library->findByPath(absolute);
        if (!record)
            record = m_deps.library->findByPath(QDir::toNativeSeparators(absolute));
        if (!record) {
            const QString canonical = info.canonicalFilePath();
            if (!canonical.isEmpty() && canonical != absolute)
                record = m_deps.library->findByPath(canonical);
        }
        if (record)
            libraryId = record->id;
    }
    startOpen(absolute, {}, libraryId);
}

void ReaderController::openDocument(qint64 libraryId)
{
    if (!m_deps.library) {
        failOpen(tr("The library is not available."));
        return;
    }
    const auto record = m_deps.library->findById(libraryId);
    if (!record) {
        failOpen(tr("This book is no longer in your library."));
        return;
    }
    const QFileInfo info(record->filePath);
    if (!info.exists() || !info.isFile()) {
        const QString name = record->title.isEmpty() ? info.fileName() : record->title;
        failOpen(tr("\u201C%1\u201D could not be opened because the file was moved or deleted.").arg(name));
        return;
    }
    startOpen(record->filePath, {}, libraryId);
}

void ReaderController::submitPassword(const QString& password)
{
    if (m_pendingPath.isEmpty()) {
        qCWarning(lcReader) << "submitPassword() without a pending open";
        return;
    }
    startOpen(m_pendingPath, password, m_pendingLibraryId);
}

void ReaderController::cancelPassword()
{
    ++m_openGeneration;
    m_openWatcher = nullptr; // still finishes in the background, then deletes itself
    m_openResult.reset();
    m_pendingPath.clear();
    m_pendingLibraryId = -1;
    setLoading(false);
}

void ReaderController::close()
{
    if (m_loading || !m_pendingPath.isEmpty())
        cancelPassword();
    teardownDocument(true);
}

bool ReaderController::waitForOpen(int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    while (m_openWatcher) {
        if (timer.elapsed() > timeoutMs)
            return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        if (m_openWatcher && !m_openWatcher->isFinished())
            QThread::msleep(2);
    }
    return true;
}

void ReaderController::startOpen(const QString& path, const QString& password, qint64 libraryId)
{
    const quint64 generation = ++m_openGeneration;
    m_pendingPath = path;
    m_pendingLibraryId = libraryId;
    setError({});
    setLoading(true);

    auto result = std::make_shared<OpenResult>();
    m_openResult = result;

    auto* watcher = new QFutureWatcher<void>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, generation] {
        watcher->deleteLater();
        if (m_openWatcher == watcher)
            m_openWatcher = nullptr;
        if (generation != m_openGeneration)
            return; // superseded or cancelled
        finishOpen();
    });
    m_openWatcher = watcher;

    qCInfo(lcReader) << "Opening" << path;
    watcher->setFuture(QtConcurrent::run([result, path, password] {
        try {
            auto opened = PdfDocumentFactory::open(path, password);
            if (!opened.ok()) {
                result->error = opened.error();
                return;
            }
            result->document = std::move(opened).value();
            // Outline extraction parses the document; keep it off the GUI thread.
            result->outline = result->document->outline();
            result->ok = true;
        } catch (const std::exception& e) {
            result->ok = false;
            result->document.reset();
            result->error = Error(ErrorCode::Unknown, QString::fromLocal8Bit(e.what()));
        } catch (...) {
            result->ok = false;
            result->document.reset();
            result->error = Error(ErrorCode::Unknown, QStringLiteral("unexpected exception while opening"));
        }
    }));
}

void ReaderController::finishOpen()
{
    std::shared_ptr<OpenResult> result = std::move(m_openResult);
    m_openResult.reset();
    if (!result) {
        setLoading(false);
        return;
    }

    if (result->ok && result->document) {
        const qint64 libraryId = m_pendingLibraryId;
        m_pendingPath.clear();
        m_pendingLibraryId = -1;
        applyDocument(std::move(result->document), libraryId, std::move(result->outline));
        setLoading(false);
        qCInfo(lcReader) << "Opened" << filePath() << "with" << pageCount() << "pages";
        emit documentOpened();
        return;
    }

    switch (result->error.code) {
    case ErrorCode::PasswordRequired:
        emit passwordRequested(false); // stays loading until submit/cancel
        return;
    case ErrorCode::IncorrectPassword:
        emit passwordRequested(true);
        return;
    default: break;
    }

    const QString name = QFileInfo(m_pendingPath).fileName();
    qCWarning(lcReader) << "Could not open" << m_pendingPath << ":" << result->error.message;
    QString message;
    if (result->error.code == ErrorCode::FileNotFound)
        message = tr("\u201C%1\u201D could not be found. It may have been moved or deleted.").arg(name);
    else
        message = tr("Could not open \u201C%1\u201D. %2").arg(name, describe(result->error.code));
    failOpen(message);
}

void ReaderController::failOpen(const QString& message)
{
    ++m_openGeneration;
    m_openWatcher = nullptr;
    m_openResult.reset();
    m_pendingPath.clear();
    m_pendingLibraryId = -1;
    setLoading(false);
    setError(message);
    qCWarning(lcReader) << "Open failed:" << message;
    emit openFailed(message);
}

void ReaderController::applyDocument(PdfDocumentPtr doc, qint64 libraryId, std::vector<PdfOutlineItem> outline)
{
    teardownDocument(true); // the previous book, if any

    m_document = std::move(doc);
    m_libraryId = libraryId;
    m_metadata = m_document->metadata();
    m_registryId = m_deps.registry->add(m_document);
    m_renderDocId = nextRenderDocId();
    m_linkCache.clear();
    m_outline->setOutline(std::move(outline));
    m_bookmarks->setDocument(m_deps.bookmarks ? libraryId : -1);

    restorePosition();

    if (m_libraryId >= 0) {
        const QDateTime now = QDateTime::currentDateTimeUtc();
        if (m_deps.history)
            m_deps.history->recordOpened(m_libraryId, now);
        else if (m_deps.library)
            m_deps.library->updateLastOpened(m_libraryId, now);
        if (m_deps.library) {
            // Files imported while encrypted have no page count / title yet.
            const auto record = m_deps.library->findById(m_libraryId);
            if (record && (record->pageCount <= 0 || record->title.trimmed().isEmpty())) {
                const QString t = record->title.trimmed().isEmpty() ? title() : record->title;
                const QString a = record->author.trimmed().isEmpty() ? author() : record->author;
                m_deps.library->updateMetadata(m_libraryId, t, a, pageCount());
            }
        }
    }

    emit documentChanged();
    emit imageUrlBaseChanged();
    emit layoutModeChanged();
    emit coverModeChanged();
    emit rotationChanged();
    emit currentPageChanged();
    emit historyChanged();
    emit bookmarkStateChanged();
    emit highlightsChanged();
    emit selectionChanged();
}

void ReaderController::restorePosition()
{
    AppSettings* s = m_deps.settings;
    LayoutMode layout = layoutModeFromString(s->defaultLayout(), LayoutMode::Double);
    CoverMode cover = coverModeFromString(s->coverMode(), CoverMode::Auto);
    QString zoomMode = s->defaultZoom();
    qreal zoomFactor = 1.0;
    int page = 0;
    int rotation = 0;

    if (m_libraryId >= 0 && m_deps.history && s->rememberLastPosition()) {
        if (const auto p = m_deps.history->progress(m_libraryId)) {
            page = p->currentPage;
            if (!p->readingLayout.isEmpty())
                layout = layoutModeFromString(p->readingLayout, layout);
            if (!p->coverMode.isEmpty())
                cover = coverModeFromString(p->coverMode, cover);
            rotation = normalizeRotation(p->rotation);
            if (!p->zoomMode.isEmpty()) {
                zoomMode = p->zoomMode;
                zoomFactor = p->zoomLevel;
            }
        }
    }

    m_rotation = rotation;
    m_coverMode = cover;
    m_pages->setDocument(m_document, m_renderDocId);
    m_pages->setViewRotation(m_rotation);

    m_animation->abort();
    ReadingLayout& l = m_navigation->layout();
    l.setMode(layout);
    l.setCoverMode(cover);
    updateFirstPagePortrait();

    if (zoomMode == QLatin1String("custom"))
        m_zoom->setFactor(zoomFactor);
    else
        m_zoom->setModeString(zoomMode); // fitPage | fitWidth | 100

    updateAnimationMode();
    // Emits currentPageChanged -> onNavigationChanged() syncs the animation
    // spread, zoom content size and visible pages.
    m_navigation->reset(m_document->pageCount(), page);
    if (layout == LayoutMode::Continuous)
        emit scrollToPageRequested(currentPage());
}

void ReaderController::teardownDocument(bool emitSignals)
{
    if (!m_document)
        return;

    saveProgress();
    m_saveTimer.stop();
    m_search->cancel();
    m_animation->abort();

    m_pages->setDocument(nullptr, 0); // cancels page renders, drops their cache entries
    if (m_deps.renderer)
        m_deps.renderer->cancelDocument(m_registryId);
    m_deps.cache->removeDocument(m_registryId);
    m_deps.registry->remove(m_registryId);

    const bool hadSearch = !m_searchQuery.isEmpty() || m_searchResults->rowCount() > 0;
    m_searchResults->clear();
    m_searchQuery.clear();
    m_searchProgress = 0;
    m_currentSearchIndex = -1;
    m_currentHitPage = -1;
    m_currentHitChar = -1;
    m_searchKeepPosition = false;
    m_searchId = 0;

    m_selPage = m_selAnchor = m_selFocus = -1;
    m_selectedTextValid = false;
    m_linkCache.clear();
    m_outline->clear();
    m_bookmarks->setDocument(-1);

    m_document.reset();
    m_registryId = 0;
    m_renderDocId = 0;
    m_libraryId = -1;
    m_metadata = PdfMetadata{};
    m_rotation = 0;
    m_navigation->reset(0, 0);

    if (emitSignals) {
        if (hadSearch) {
            ++m_highlightRevision;
            emit highlightsChanged();
            emit searchStateChanged();
        }
        ++m_selectionRevision;
        emit selectionChanged();
        emit documentChanged();
        emit imageUrlBaseChanged();
        emit rotationChanged();
        emit currentPageChanged();
        emit bookmarkStateChanged();
        emit documentClosed();
    }
}

void ReaderController::setLoading(bool on)
{
    if (m_loading == on)
        return;
    m_loading = on;
    emit loadingChanged();
}

void ReaderController::setError(const QString& message)
{
    if (m_error == message)
        return;
    m_error = message;
    emit errorMessageChanged();
}

// =============================================================== navigation

bool ReaderController::next()
{
    if (!m_document)
        return false;
    if (m_navigation->layout().mode() == LayoutMode::Continuous) {
        if (!m_navigation->next())
            return false;
        emit scrollToPageRequested(currentPage());
        return true;
    }
    if (animationsEnabled()) {
        if (!m_animation->isBusy() && m_animation->currentSpread() != m_navigation->currentSpread())
            syncAnimationSpread();
        return m_animation->requestTurn(TurnDirection::Forward);
    }
    return m_navigation->next();
}

bool ReaderController::previous()
{
    if (!m_document)
        return false;
    if (m_navigation->layout().mode() == LayoutMode::Continuous) {
        if (!m_navigation->previous())
            return false;
        emit scrollToPageRequested(currentPage());
        return true;
    }
    if (animationsEnabled()) {
        if (!m_animation->isBusy() && m_animation->currentSpread() != m_navigation->currentSpread())
            syncAnimationSpread();
        return m_animation->requestTurn(TurnDirection::Backward);
    }
    return m_navigation->previous();
}

bool ReaderController::first()
{
    if (!m_document)
        return false;
    const bool moved = m_navigation->first();
    if (!moved && m_animation->isBusy())
        syncAnimationSpread(); // a jump always cancels a running turn
    if (moved && m_navigation->layout().mode() == LayoutMode::Continuous)
        emit scrollToPageRequested(currentPage());
    return moved;
}

bool ReaderController::last()
{
    if (!m_document)
        return false;
    const bool moved = m_navigation->last();
    if (!moved && m_animation->isBusy())
        syncAnimationSpread();
    if (moved && m_navigation->layout().mode() == LayoutMode::Continuous)
        emit scrollToPageRequested(currentPage());
    return moved;
}

bool ReaderController::goToPage(int page, bool recordHistory)
{
    if (!m_document || page < 0 || page >= pageCount())
        return false;
    const bool ok = m_navigation->goToPage(page, recordHistory);
    if (ok && m_animation->isBusy())
        syncAnimationSpread();
    if (ok && m_navigation->layout().mode() == LayoutMode::Continuous)
        emit scrollToPageRequested(page);
    return ok;
}

bool ReaderController::goBack()
{
    if (!m_document || !m_navigation->goBack())
        return false;
    if (m_navigation->layout().mode() == LayoutMode::Continuous)
        emit scrollToPageRequested(currentPage());
    return true;
}

bool ReaderController::goForward()
{
    if (!m_document || !m_navigation->goForward())
        return false;
    if (m_navigation->layout().mode() == LayoutMode::Continuous)
        emit scrollToPageRequested(currentPage());
    return true;
}

void ReaderController::setContinuousPage(int page)
{
    if (!m_document || m_navigation->layout().mode() != LayoutMode::Continuous)
        return;
    if (page < 0 || page >= pageCount())
        return;
    m_navigation->setCurrentPageExact(page);
}

void ReaderController::onNavigationChanged()
{
    if (m_document) {
        if (m_applyingTurn)
            m_animation->setPageAspect(pageAspect(currentPage()));
        else
            syncAnimationSpread();
        updateZoomContent();
        updateVisiblePages();
        scheduleSave();
    }
    emit currentPageChanged();
    emit bookmarkStateChanged();
}

void ReaderController::onTurnCompleted(TurnDirection direction, const Spread& spread)
{
    Q_UNUSED(direction);
    if (!m_document)
        return;
    const int anchor = ReadingLayout::anchorPage(spread);
    if (anchor < 0 || anchor >= pageCount())
        return;
    // The animation already shows `spread`; don't let the navigation update
    // call setCurrentSpread() (which would abort queued turns).
    m_applyingTurn = true;
    m_navigation->goToPage(anchor, false);
    m_applyingTurn = false;
}

void ReaderController::syncAnimationSpread()
{
    const Spread spread = m_navigation->currentSpread();
    if (m_animation->isBusy() || m_animation->currentSpread() != spread)
        m_animation->setCurrentSpread(spread);
    if (m_document)
        m_animation->setPageAspect(pageAspect(currentPage()));
}

void ReaderController::updateAnimationMode()
{
    const bool enabled = animationsEnabled();
    if (!enabled && m_animation->isBusy())
        m_animation->finishNow();
    m_animation->setInstant(!enabled);
    if (enabled != m_animationsEnabled) {
        m_animationsEnabled = enabled;
        emit animationModeChanged();
    }
}

QList<int> ReaderController::visiblePageList() const
{
    QList<int> pages;
    if (!m_document)
        return pages;
    const int count = pageCount();
    if (m_navigation->layout().mode() == LayoutMode::Continuous) {
        const int cur = currentPage();
        pages.append(cur);
        if (cur + 1 < count)
            pages.append(cur + 1);
        if (cur - 1 >= 0)
            pages.append(cur - 1);
        return pages;
    }
    const Spread s = m_navigation->currentSpread();
    if (s.first >= 0)
        pages.append(s.first);
    if (s.second >= 0)
        pages.append(s.second);
    return pages;
}

bool ReaderController::isPageVisible(int page) const
{
    if (!m_document || page < 0)
        return false;
    if (m_navigation->layout().mode() == LayoutMode::Continuous)
        return page == currentPage();
    return m_navigation->currentSpread().contains(page);
}

void ReaderController::updateVisiblePages()
{
    if (!m_document || !m_pages)
        return;
    AppSettings* s = m_deps.settings;
    const QList<int> visible = visiblePageList();

    // Adjacent spreads are always prepared (the page turn shows them);
    // further spreads only with background prerendering enabled.
    const int distance = s->backgroundPrerender() ? std::max(1, s->prerenderDistance()) : 1;
    QList<int> prefetch;
    const ReadingLayout& layout = m_navigation->layout();
    if (layout.mode() == LayoutMode::Continuous) {
        const int cur = currentPage();
        for (int d = 1; d <= distance; ++d) {
            const int n = cur + 1 + d;
            const int p = cur - 1 - d;
            if (n < pageCount())
                prefetch.append(n);
            if (p >= 0)
                prefetch.append(p);
        }
    } else {
        Spread forward = m_navigation->currentSpread();
        Spread backward = forward;
        for (int d = 1; d <= distance; ++d) {
            if (const auto n = layout.next(forward)) {
                forward = *n;
                for (int p : {n->first, n->second})
                    if (p >= 0)
                        prefetch.append(p);
            }
            if (const auto b = layout.previous(backward)) {
                backward = *b;
                for (int p : {b->first, b->second})
                    if (p >= 0)
                        prefetch.append(p);
            }
        }
    }

    // Pixel size of one page as currently displayed.
    const qreal dpr = qGuiApp ? qGuiApp->devicePixelRatio() : 1.0;
    const QSizeF pts = pageSizePoints(currentPage());
    const qreal scale = m_zoom->contentScale() * dpr;
    QSize hint;
    if (pts.width() > 0 && pts.height() > 0 && std::isfinite(scale) && scale > 0) {
        const int w = std::clamp(int(std::lround(pts.width() * scale)), 64, kMaxHintWidth);
        hint = QSize(w, std::max(1, int(std::lround(w * pts.height() / pts.width()))));
    }
    m_pages->setVisiblePages(visible, prefetch, hint);
}

void ReaderController::updateZoomContent()
{
    if (!m_document)
        return;
    const QSizeF size = spreadSizePoints();
    if (size.width() > 0 && size.height() > 0)
        m_zoom->setContentSize(size);
}

void ReaderController::updateFirstPagePortrait()
{
    if (!m_document || m_document->pageCount() <= 0)
        return;
    const QSizeF size = m_document->page(0).displaySize(m_rotation);
    m_navigation->layout().setFirstPageIsPortrait(size.height() > size.width());
}

// ===================================================================== view

void ReaderController::toggleDoublePage()
{
    const LayoutMode mode = m_navigation->layout().mode();
    setLayoutMode(toString(mode == LayoutMode::Double ? LayoutMode::Single : LayoutMode::Double));
}

void ReaderController::rotateClockwise()
{
    setRotationInternal(m_rotation + 1);
}

void ReaderController::rotateCounterClockwise()
{
    setRotationInternal(m_rotation + 3);
}

void ReaderController::setRotationInternal(int quarterTurns)
{
    if (!m_document)
        return;
    const int rotation = normalizeRotation(quarterTurns);
    if (rotation == m_rotation)
        return;
    m_animation->abort();
    m_rotation = rotation;
    m_linkCache.clear();
    m_pages->setViewRotation(rotation);
    updateFirstPagePortrait();
    // Re-anchor (Auto cover may change with the first page's orientation);
    // emits currentPageChanged -> spread, zoom content, visible pages, save.
    m_navigation->setCoverMode(m_coverMode);
    if (!m_searchQuery.isEmpty())
        restartSearch(true); // hit rectangles depend on the rotation
    bumpSelection();         // selection rects too
    emit rotationChanged();
    if (m_navigation->layout().mode() == LayoutMode::Continuous)
        emit scrollToPageRequested(currentPage());
}

qreal ReaderController::pageAspect(int page) const
{
    const QSizeF size = pageSizePoints(page);
    if (size.width() <= 0 || size.height() <= 0)
        return kDefaultAspect;
    return size.height() / size.width();
}

QSizeF ReaderController::pageSizePoints(int page) const
{
    if (!m_document || page < 0 || page >= m_document->pageCount())
        return {};
    return m_document->page(page).displaySize(m_rotation);
}

QString ReaderController::thumbnailUrl(int page, int width) const
{
    if (!m_document || page < 0 || page >= pageCount() || width <= 0)
        return {};
    return imageUrlBase() + QStringLiteral("%1/%2/%3").arg(page).arg(width).arg(m_rotation);
}

QSizeF ReaderController::spreadSizePoints() const
{
    if (!m_document)
        return {};
    if (m_navigation->layout().mode() == LayoutMode::Double) {
        const Spread s = m_navigation->currentSpread();
        QSizeF a = pageSizePoints(s.first);
        QSizeF b = pageSizePoints(s.second);
        // An empty slot (cover alone, odd last page) keeps the book's width.
        if (a.isEmpty())
            a = b;
        if (b.isEmpty())
            b = a;
        return QSizeF(a.width() + b.width(), std::max(a.height(), b.height()));
    }
    return pageSizePoints(currentPage());
}

QString ReaderController::layoutMode() const
{
    return toString(m_navigation->layout().mode());
}

void ReaderController::setLayoutMode(const QString& mode)
{
    const LayoutMode current = m_navigation->layout().mode();
    const LayoutMode next = layoutModeFromString(mode, current);
    if (next == current)
        return;
    m_animation->abort();
    m_navigation->setLayoutMode(next); // re-anchors and syncs via onNavigationChanged()
    updateAnimationMode();
    emit layoutModeChanged();
    if (next == LayoutMode::Continuous && m_document)
        emit scrollToPageRequested(currentPage());
}

QString ReaderController::coverMode() const
{
    return toString(m_coverMode);
}

void ReaderController::setCoverMode(const QString& mode)
{
    const CoverMode cover = coverModeFromString(mode, m_coverMode);
    if (cover == m_coverMode)
        return;
    m_coverMode = cover;
    m_animation->abort();
    m_navigation->setCoverMode(cover);
    emit coverModeChanged();
    scheduleSave();
}

int ReaderController::rotation() const
{
    return m_rotation;
}

void ReaderController::setCurlAvailable(bool available)
{
    if (m_curlAvailable == available)
        return;
    m_curlAvailable = available;
    const bool before = m_animationsEnabled;
    updateAnimationMode();
    if (before == m_animationsEnabled)
        emit animationModeChanged(); // curlAvailable itself changed
}

bool ReaderController::animationsEnabled() const
{
    return m_deps.settings->smoothAnimation() && m_curlAvailable
        && m_navigation->layout().mode() != LayoutMode::Continuous;
}

// =================================================================== search

void ReaderController::search(const QString& query, bool matchCase, bool wholeWord)
{
    if (!m_document)
        return;
    if (query.trimmed().isEmpty()) {
        clearSearch();
        return;
    }
    SearchFlags flags;
    if (matchCase)
        flags |= SearchFlag::MatchCase;
    if (wholeWord)
        flags |= SearchFlag::WholeWord;
    m_searchQuery = query;
    m_searchFlags = flags;
    restartSearch(false);
}

void ReaderController::restartSearch(bool keepPosition)
{
    m_search->cancel();
    m_searchResults->clear();
    if (!keepPosition) {
        m_currentHitPage = -1;
        m_currentHitChar = -1;
    }
    m_currentSearchIndex = -1;
    m_searchKeepPosition = keepPosition && m_currentHitPage >= 0;
    m_searchProgress = 0;
    m_search->start(m_document, m_searchQuery, m_searchFlags, std::max(0, currentPage()), m_rotation);
    m_searchId = m_search->currentSearchId();
    ++m_highlightRevision;
    emit highlightsChanged();
    emit searchStateChanged();
}

void ReaderController::resetSearchState()
{
    m_searchResults->clear();
    m_searchQuery.clear();
    m_searchProgress = 0;
    m_currentSearchIndex = -1;
    m_currentHitPage = -1;
    m_currentHitChar = -1;
    m_searchKeepPosition = false;
    m_searchId = 0;
    ++m_highlightRevision;
    emit highlightsChanged();
    emit searchStateChanged();
}

void ReaderController::clearSearch()
{
    m_search->cancel();
    resetSearchState();
}

void ReaderController::onSearchHits(quint64 searchId, const QList<PdfSearchHit>& hits)
{
    if (searchId != m_searchId || m_searchQuery.isEmpty() || hits.isEmpty() || !m_document)
        return;
    m_searchResults->append(hits);
    if (m_searchKeepPosition) {
        // Re-run after a rotation: keep the result the user was on.
        m_currentSearchIndex = rowOfCurrentHit();
        if (m_currentSearchIndex >= 0)
            m_searchKeepPosition = false;
    } else if (m_currentSearchIndex < 0) {
        // The engine scans from the current page and wraps, so the first
        // batch holds the first hit at/after the current page.
        setCurrentSearchRow(m_searchResults->firstRowFromPage(currentPage()), true);
        return; // setCurrentSearchRow emitted the change signals
    } else {
        m_currentSearchIndex = rowOfCurrentHit(); // rows may have shifted
    }
    ++m_highlightRevision;
    emit highlightsChanged();
    emit searchStateChanged();
}

int ReaderController::rowOfCurrentHit() const
{
    if (m_currentHitPage < 0)
        return -1;
    const int n = m_searchResults->rowCount();
    int row = m_searchResults->firstRowFromPage(m_currentHitPage);
    for (; row >= 0 && row < n; ++row) {
        const PdfSearchHit& h = m_searchResults->hit(row);
        if (h.page != m_currentHitPage)
            break;
        if (h.charIndex == m_currentHitChar)
            return row;
    }
    return -1;
}

void ReaderController::setCurrentSearchRow(int row, bool navigate)
{
    if (row < 0 || row >= m_searchResults->rowCount()) {
        m_currentSearchIndex = -1;
        m_currentHitPage = -1;
        m_currentHitChar = -1;
    } else {
        const PdfSearchHit& hit = m_searchResults->hit(row);
        m_currentSearchIndex = row;
        m_currentHitPage = hit.page;
        m_currentHitChar = hit.charIndex;
        if (navigate && !isPageVisible(hit.page))
            goToPage(hit.page, true);
    }
    ++m_highlightRevision;
    emit highlightsChanged();
    emit searchStateChanged();
}

void ReaderController::nextResult()
{
    const int count = m_searchResults->rowCount();
    if (count == 0)
        return;
    const int row = m_currentSearchIndex < 0 ? m_searchResults->firstRowFromPage(currentPage())
                                             : (m_currentSearchIndex + 1) % count;
    setCurrentSearchRow(row, true);
}

void ReaderController::previousResult()
{
    const int count = m_searchResults->rowCount();
    if (count == 0)
        return;
    int row = 0;
    if (m_currentSearchIndex < 0)
        row = (m_searchResults->firstRowFromPage(currentPage()) - 1 + count) % count;
    else
        row = (m_currentSearchIndex - 1 + count) % count;
    setCurrentSearchRow(row, true);
}

void ReaderController::goToResult(int row)
{
    if (row < 0 || row >= m_searchResults->rowCount())
        return;
    setCurrentSearchRow(row, true);
}

QVariantList ReaderController::searchHighlights(int page) const
{
    QVariantList out;
    const int n = m_searchResults->rowCount();
    if (n == 0 || page < 0)
        return out;
    for (int row = m_searchResults->firstRowFromPage(page); row >= 0 && row < n; ++row) {
        const PdfSearchHit& h = m_searchResults->hit(row);
        if (h.page != page)
            break;
        if (row == m_currentSearchIndex)
            continue;
        for (const QRectF& r : h.rects)
            out.append(QVariant::fromValue(r));
    }
    return out;
}

QVariantList ReaderController::currentResultRects(int page) const
{
    if (m_currentSearchIndex < 0 || m_currentSearchIndex >= m_searchResults->rowCount())
        return {};
    const PdfSearchHit& h = m_searchResults->hit(m_currentSearchIndex);
    if (h.page != page)
        return {};
    return rectsToVariant(h.rects);
}

bool ReaderController::searching() const
{
    return !m_searchQuery.isEmpty() && m_search->isRunning();
}

// ================================================================ bookmarks

QString ReaderController::defaultBookmarkTitle(int page) const
{
    const QString chapter = m_outline->titleForPage(page);
    if (!chapter.isEmpty())
        return chapter;
    return tr("Page %1").arg(page + 1);
}

void ReaderController::toggleBookmark()
{
    if (!m_document)
        return;
    if (m_libraryId < 0 || !m_deps.bookmarks) {
        emit notify(tr("Add this book to your library to use bookmarks."));
        return;
    }
    QList<int> pages;
    if (m_navigation->layout().mode() == LayoutMode::Continuous) {
        pages.append(currentPage());
    } else {
        const Spread s = m_navigation->currentSpread();
        for (int p : {s.first, s.second})
            if (p >= 0)
                pages.append(p);
    }
    bool removed = false;
    for (int p : pages) {
        if (m_bookmarks->hasBookmark(p))
            removed = m_bookmarks->removeForPage(p) || removed;
    }
    if (removed) {
        emit notify(tr("Bookmark removed"));
        return;
    }
    if (addBookmark(currentPage()) >= 0)
        emit notify(tr("Bookmark added"));
    else
        emit notify(tr("The bookmark could not be saved."));
}

qint64 ReaderController::addBookmark(int page, const QString& title)
{
    if (!m_document || page < 0 || page >= pageCount() || m_libraryId < 0)
        return -1;
    QString t = title.simplified();
    if (t.isEmpty())
        t = defaultBookmarkTitle(page);
    return m_bookmarks->add(page, t);
}

bool ReaderController::removeBookmark(qint64 bookmarkId)
{
    return m_bookmarks->remove(bookmarkId);
}

bool ReaderController::renameBookmark(qint64 bookmarkId, const QString& title)
{
    QString t = title.simplified();
    if (t.isEmpty())
        return false;
    return m_bookmarks->rename(bookmarkId, t);
}

bool ReaderController::isBookmarked(int page) const
{
    return m_bookmarks->hasBookmark(page);
}

bool ReaderController::currentPageBookmarked() const
{
    if (!m_document)
        return false;
    if (m_navigation->layout().mode() == LayoutMode::Continuous)
        return m_bookmarks->hasBookmark(currentPage());
    const Spread s = m_navigation->currentSpread();
    return (s.first >= 0 && m_bookmarks->hasBookmark(s.first)) || (s.second >= 0 && m_bookmarks->hasBookmark(s.second));
}

// ==================================================================== links

const QList<PdfLink>& ReaderController::cachedLinks(int page) const
{
    static const QList<PdfLink> kNone;
    if (!m_document || page < 0 || page >= m_document->pageCount())
        return kNone;
    auto it = m_linkCache.find(page);
    if (it == m_linkCache.end())
        it = m_linkCache.insert(page, m_document->links(page, m_rotation));
    return it.value();
}

QVariantList ReaderController::links(int page) const
{
    QVariantList out;
    for (const PdfLink& link : cachedLinks(page)) {
        QVariantMap m;
        m.insert(QStringLiteral("x"), link.rect.x());
        m.insert(QStringLiteral("y"), link.rect.y());
        m.insert(QStringLiteral("width"), link.rect.width());
        m.insert(QStringLiteral("height"), link.rect.height());
        m.insert(QStringLiteral("external"), link.kind == PdfLink::Kind::External);
        m.insert(QStringLiteral("targetPage"), link.targetPage);
        m.insert(QStringLiteral("uri"), link.uri);
        out.append(m);
    }
    return out;
}

void ReaderController::activateLink(int page, int linkIndex)
{
    const QList<PdfLink>& all = cachedLinks(page);
    if (linkIndex < 0 || linkIndex >= all.size())
        return;
    const PdfLink link = all.at(linkIndex); // copy: navigation may clear the cache
    if (link.kind == PdfLink::Kind::Internal) {
        if (link.targetPage >= 0 && link.targetPage < pageCount())
            goToPage(link.targetPage, true);
        else
            qCWarning(lcReader) << "Ignoring link to missing page" << link.targetPage;
        return;
    }
    // External links are never opened here: the UI asks the user first.
    if (!link.uri.trimmed().isEmpty())
        emit externalLinkRequested(link.uri.trimmed());
}

// ================================================================ selection

void ReaderController::bumpSelection()
{
    m_selectedTextValid = false;
    ++m_selectionRevision;
    emit selectionChanged();
}

bool ReaderController::selectionRange(int* start, int* count) const
{
    if (!hasSelection())
        return false;
    *start = std::min(m_selAnchor, m_selFocus);
    *count = std::abs(m_selFocus - m_selAnchor) + 1;
    return true;
}

void ReaderController::beginSelection(int page, QPointF normalizedPos)
{
    if (!m_document || page < 0 || page >= pageCount()) {
        clearSelection();
        return;
    }
    const int index = m_document->charIndexAt(page, normalizedPos, m_rotation, 0.02);
    m_selPage = page;
    m_selAnchor = index;
    m_selFocus = index;
    bumpSelection();
}

void ReaderController::updateSelection(int page, QPointF normalizedPos)
{
    if (!m_document || page != m_selPage || page < 0)
        return; // selection is limited to one page
    const int index = m_document->charIndexAt(page, normalizedPos, m_rotation, 0.02);
    if (index < 0)
        return; // between lines/outside text: keep the last focus
    if (m_selAnchor < 0)
        m_selAnchor = index; // drag started outside text
    if (index == m_selFocus)
        return;
    m_selFocus = index;
    bumpSelection();
}

void ReaderController::selectAllOnPage(int page)
{
    if (!m_document || page < 0 || page >= pageCount())
        return;
    const int count = m_document->charCount(page);
    if (count <= 0) {
        clearSelection();
        emit notify(tr("This page has no selectable text."));
        return;
    }
    m_selPage = page;
    m_selAnchor = 0;
    m_selFocus = count - 1;
    bumpSelection();
}

void ReaderController::clearSelection()
{
    if (m_selPage < 0 && m_selAnchor < 0 && m_selFocus < 0)
        return;
    m_selPage = m_selAnchor = m_selFocus = -1;
    bumpSelection();
}

QVariantList ReaderController::selectionRects(int page) const
{
    int start = 0;
    int count = 0;
    if (page != m_selPage || !selectionRange(&start, &count))
        return {};
    return rectsToVariant(m_document->textRects(page, start, count, m_rotation));
}

bool ReaderController::hasSelection() const
{
    return m_document && m_selPage >= 0 && m_selAnchor >= 0 && m_selFocus >= 0;
}

QString ReaderController::selectedText() const
{
    if (!m_selectedTextValid) {
        int start = 0;
        int count = 0;
        m_selectedTextCache.clear();
        if (selectionRange(&start, &count)) {
            QString t = m_document->text(m_selPage, start, count);
            t.replace(QLatin1String("\r\n"), QLatin1String("\n"));
            t.replace(QLatin1Char('\r'), QLatin1Char('\n'));
            t.remove(QChar(0));
            m_selectedTextCache = t;
        }
        m_selectedTextValid = true;
    }
    return m_selectedTextCache;
}

bool ReaderController::copySelection()
{
    const QString text = selectedText();
    if (text.trimmed().isEmpty())
        return false;
    QClipboard* clipboard = qGuiApp ? QGuiApplication::clipboard() : nullptr;
    if (!clipboard)
        return false;
    clipboard->setText(text);
    emit notify(tr("Copied to clipboard"));
    return true;
}

// ================================================================= getters

QString ReaderController::title() const
{
    if (!m_document)
        return {};
    const QString t = m_metadata.title.simplified();
    if (!t.isEmpty())
        return t;
    return QFileInfo(m_document->filePath()).completeBaseName();
}

QString ReaderController::author() const
{
    return m_document ? m_metadata.author.simplified() : QString();
}

QString ReaderController::filePath() const
{
    return m_document ? m_document->filePath() : QString();
}

QVariantMap ReaderController::metadata() const
{
    QVariantMap m;
    if (!m_document)
        return m;
    auto date = [](const QDateTime& d) { return d.isValid() ? QVariant(d) : QVariant(); };
    m.insert(QStringLiteral("title"), title());
    m.insert(QStringLiteral("author"), author());
    m.insert(QStringLiteral("subject"), m_metadata.subject);
    m.insert(QStringLiteral("keywords"), m_metadata.keywords);
    m.insert(QStringLiteral("creator"), m_metadata.creator);
    m.insert(QStringLiteral("producer"), m_metadata.producer);
    m.insert(QStringLiteral("creationDate"), date(m_metadata.creationDate));
    m.insert(QStringLiteral("modificationDate"), date(m_metadata.modificationDate));
    m.insert(QStringLiteral("pageCount"), pageCount());
    qint64 size = m_metadata.fileSize;
    if (size <= 0)
        size = QFileInfo(m_document->filePath()).size();
    m.insert(QStringLiteral("fileSize"), size);
    const int v = m_metadata.pdfVersion;
    m.insert(QStringLiteral("pdfVersion"), v > 0 ? QStringLiteral("%1.%2").arg(v / 10).arg(v % 10) : QString());
    m.insert(QStringLiteral("encrypted"), m_metadata.encrypted);
    m.insert(QStringLiteral("filePath"), m_document->filePath());
    return m;
}

int ReaderController::pageCount() const
{
    return m_document ? m_document->pageCount() : 0;
}

QString ReaderController::imageUrlBase() const
{
    if (m_registryId == 0)
        return {};
    return QStringLiteral("image://flipx/%1/").arg(m_registryId);
}

int ReaderController::currentPage() const
{
    return m_navigation->currentPage();
}

int ReaderController::firstVisiblePage() const
{
    if (!m_document)
        return -1;
    if (m_navigation->layout().mode() == LayoutMode::Continuous)
        return currentPage();
    return m_navigation->currentSpread().first;
}

int ReaderController::secondVisiblePage() const
{
    if (!m_document || m_navigation->layout().mode() == LayoutMode::Continuous)
        return -1;
    return m_navigation->currentSpread().second;
}

qreal ReaderController::progress() const
{
    const int count = pageCount();
    if (count <= 0)
        return 0.0;
    int highest = currentPage();
    if (m_navigation->layout().mode() != LayoutMode::Continuous) {
        const Spread s = m_navigation->currentSpread();
        highest = std::max(s.first, s.second);
    }
    return std::clamp(qreal(highest + 1) / count, 0.0, 1.0);
}

bool ReaderController::canGoNext() const
{
    return m_document && m_navigation->canGoNext();
}

bool ReaderController::canGoPrevious() const
{
    return m_document && m_navigation->canGoPrevious();
}

bool ReaderController::canGoBack() const
{
    return m_document && m_navigation->canGoBack();
}

bool ReaderController::canGoForward() const
{
    return m_document && m_navigation->canGoForward();
}

// =============================================================== persistence

void ReaderController::scheduleSave()
{
    if (m_document && m_libraryId >= 0 && m_deps.history)
        m_saveTimer.start();
}

void ReaderController::saveProgress()
{
    m_saveTimer.stop();
    if (!m_document || m_libraryId < 0 || !m_deps.history)
        return;
    ReadingProgress p;
    p.documentId = m_libraryId;
    p.currentPage = currentPage();
    p.zoomLevel = m_zoom->factor();
    p.readingLayout = layoutMode();
    p.zoomMode = m_zoom->modeString();
    p.coverMode = coverMode();
    p.rotation = m_rotation;
    p.lastUpdated = QDateTime::currentDateTimeUtc();
    if (!m_deps.history->saveProgress(p)) {
        qCWarning(lcReader) << "Could not save the reading position of document" << m_libraryId;
        return;
    }
    emit progressSaved(m_libraryId, p.currentPage, pageCount());
}

} // namespace flipx
