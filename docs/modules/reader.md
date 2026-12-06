# Reader module (`src/reader`, library `flipx_reader`)

The reader module is the controller layer of a reading session. It sits
between the PDF engine (`flipx_pdf`), storage (`flipx_storage`), the page-turn
engine (`flipx_animation`) and the QML user interface, and is exposed to QML as
the singleton `Reader` (`ReaderController`).

```
            QML (BookView, sidebars, toolbars)
                 |  properties / Q_INVOKABLEs / signals
          +------v----------------------------------------------+
          | ReaderController                                    |
          |  NavigationController  ZoomController  OutlineModel |
          |  PageManager           SearchResultsModel           |
          |  AnimationController   BookmarkModel                |
          +---+-----------+-------------+-----------------------+
              |           |             |
        PdfRenderer  PdfSearchEngine  Library/History/Bookmark repositories
              |
        PageTextureCache  <---- PdfImageProvider ("image://flipx/...") + DocumentRegistry
```

All page numbers in the public API are 0-based; QML adds 1 for display.

## Components

### ReadingLayout (pure value type)
Spread arithmetic for every layout. Single and Continuous use one page per
spread (`{page, -1}`). Double uses either

* **cover alone**: `{-1,0}, {1,2}, {3,4}, ...` (last may be `{n-1,-1}`), or
* **no cover**: `{0,1}, {2,3}, ...` (last may be `{n-1,-1}`).

`CoverMode::Auto` resolves to cover-alone only when the document has at least
3 pages *and* page 0 (as displayed, i.e. after rotation) is portrait; FlipX
never assumes every PDF has a cover. Spread index arithmetic is O(1):
cover-alone index = `page == 0 ? 0 : (page + 1) / 2`, no-cover index =
`page / 2`. `next()/previous()` accept spreads produced by *another* layout
(they locate the spread holding the highest/lowest page first), which keeps
the page-turn engine consistent across layout switches. Everything is robust
for 0, 1 and 2 pages and clamps out-of-range pages.

### NavigationController
Current page + layout, plus back/forward history for jumps (links, outline,
search results, explicit "go to page"). `goToPage(p, true)` pushes the old
page, clears the forward stack and caps the back stack at 100 entries (oldest
dropped). Turns (`next/previous`) never record history. `setCurrentPageExact`
sets the page without spread re-anchoring for the continuous view. Layout and
cover changes re-anchor to the start of the spread containing the current page.

### ZoomController
Modes `fitPage`, `fitWidth`, `custom`. Factors are relative to fit-page
(1.0 = the whole spread visible) and clamped to [0.25, 6]. Steps:
0.25, 0.33, 0.5, 0.67, 0.75, 0.9, 1, 1.1, 1.25, 1.5, 1.75, 2, 2.5, 3, 4, 5, 6;
`zoomIn/zoomOut` move from the *effective* factor (so zooming in from
fit-width continues from there). Fit-width factor = `fitWidthScale / fitPageScale`.

**Percent** is relative to physical size: 100 % shows one PDF point (1/72 in)
at 96 logical px per inch, i.e. `contentScale == 96/72`. `actualSize()` pins
the custom zoom to 100 % across viewport/content changes until another zoom
command is issued. Invalid (zero, negative, NaN) sizes are ignored.

### PageManager (implements `PageImageSource`)
The bridge between the renderer and `PageCurlItem`:

* `image(page, size, urgency)` returns the best cached image *now*
  (`PageTextureCache::best`) and schedules a render if the exact bucket is
  missing. Widths are bucketed up to multiples of 64 px so small resizes and
  zoom steps reuse renders; heights are aspect-correct from `pageSize()`;
  sizes are clamped to 8192 px per edge and 40 MP.
* `setVisiblePages(visible, prefetch, hint)` pins visible pages and the first
  four prefetch entries (the next and previous spreads, needed by the page
  turn) in the cache, cancels speculative (non-visible) jobs for pages that
  are no longer near, and schedules renders: Visible > Adjacent (first 4
  prefetch entries) > Prefetch. With background prerendering disabled only
  the adjacent entries are prepared.
* In-flight requests are tracked per (page, width); repeated requests only
  raise the priority (the renderer coalesces identical jobs).
* Failed pages are remembered and not retried until the document/rotation
  changes; the view simply shows no image (no placeholder bitmap).
* `setDocument` / `setViewRotation` cancel all jobs, drop cache entries of the
  old document and emit `sourceReset()`; finished renders emit
  `imageUpdated(page)`.

PageManager uses its own *render document id* (`1<<62 | counter`), disjoint
from the registry ids used by the image provider, so the two pipelines never
coalesce or cancel each other's jobs.

### DocumentRegistry + PdfImageProvider
`DocumentRegistry` maps a process-unique id to an open `PdfDocumentPtr`
(mutex-protected; called from QML loader threads). `PdfImageProvider` serves
`image://flipx/<docId>/<page>/<width>[/<rotation>]`:

1. `requestImageResponse` (loader thread) parses the id, resolves the document,
   computes an aspect-correct pixel size (`requestedSize` wins over the id's
   width; height-only requests derive the width; width 16..4096 px, height
   <= 8192 px and <= 32 MP for hostile aspect ratios) and returns a
   `QQuickImageResponse` immediately. Malformed ids, unknown documents, bad
   pages and a missing renderer produce an error-string response, never a crash.
2. The render is requested by queuing a lambda onto the renderer's (GUI)
   thread. There the `PageTextureCache` is consulted (exact key) — the cache
   is only ever touched on the GUI thread. On a miss a small `RenderWatcher`
   QObject (child of the renderer) connects to `pageRendered`/`renderFailed`,
   filters by job id, fills the cache and completes the response.
3. Response state is shared via `shared_ptr<ResponseState>` guarded by a mutex;
   the response's destructor clears the back-pointer, so a late delivery never
   touches a deleted response. Delivery is idempotent. `cancel()` marks the
   state, cancels the render job on the renderer thread and finishes the
   response. Widths <= 320 px use `RenderPriority::Thumbnail`.

### Models (`ReaderModels.h`)
* **OutlineModel** — iterative (non-recursive) pre-order flattening of the
  untrusted outline (depth cap 64, node cap 100 000); top level expanded,
  deeper levels collapsed; `toggle` inserts/removes only the affected rows.
  `titleForPage(p)` = entry with the greatest start page <= p (deepest wins ties).
* **SearchResultsModel** — rows kept sorted by (page, charIndex) even though the
  engine streams pages starting at the current page and wrapping; a batch for
  one page is inserted with a single `beginInsertRows`. `firstRowFromPage`
  wraps to row 0.
* **BookmarkModel** — thin cache over `BookmarkRepository`, reloaded on every
  change; titles are whitespace-simplified.

### ReaderController
* **Opening** is asynchronous: `QtConcurrent::run` calls
  `PdfDocumentFactory::open` and extracts the outline on the worker. A
  generation counter discards superseded/cancelled opens; `QFutureWatcher`
  delivers the result on the GUI thread. `PasswordRequired` /
  `IncorrectPassword` emit `passwordRequested(previousAttemptWrong)` and keep
  `loading` set; `submitPassword` retries, `cancelPassword` clears it. Other
  failures emit `openFailed` with a friendly message built from
  `describe(ErrorCode)`; a failed open leaves the currently open book intact.
* `openDocument(libraryId)` resolves the path through `LibraryRepository`
  (missing file → "...moved or deleted..."). `open(url)/openPath(path)` look
  the file up by path (cleaned, native, canonical) so library books keep their
  persistence; other files are readable with `libraryId == -1`.
* **Closing / switching** saves progress, cancels the search, aborts the turn,
  cancels renders (`PageManager::setDocument(nullptr)`,
  `renderer->cancelDocument(registryId)`), removes cache entries and the
  registry entry.
* **Restore** for library books with `rememberLastPosition`: page, layout,
  zoom mode/factor, cover mode and rotation from `reading_progress`; otherwise
  `defaultLayout`, `defaultZoom`, `coverMode` from `AppSettings`. Opening also
  records history (`recordOpened`) and fills in title/page count in the
  library when they were unknown (books imported while encrypted).
* **Turning**: `animationsEnabled = smoothAnimation && curlAvailable && layout
  != continuous`. With animations, `next/previous` call
  `AnimationController::requestTurn` (spread resolver = `ReadingLayout`
  next/previous); `turnCompleted` navigates to the spread's anchor page while
  `m_applyingTurn` is set, so the resulting navigation change does not call
  `setCurrentSpread()` (which would abort queued turns). Without animations
  navigation is immediate and the animation's spread is synced.
  `first/last/goToPage/goBack/goForward` are instant jumps (they abort a
  running turn). In continuous mode `next/previous/goToPage` emit
  `scrollToPageRequested`; `setContinuousPage` updates the page without
  history. Speed and threshold follow `AppSettings` NOTIFY signals; the page
  aspect is pushed on every page change.
* **Visible pages / prefetch**: current spread pages + `prerenderDistance`
  spreads either side (next spread first), at a pixel width derived from the
  zoom's content scale and the device pixel ratio.
* **Zoom content** is the current spread's size in points (double spreads use
  both pages; an empty slot borrows the other page's width) and is updated on
  every spread/layout/rotation change.
* **Search**: `PdfSearchEngine` starts at the current page and wraps; the first
  batch therefore contains the first hit at/after the current page, which
  becomes current and is navigated to (with history). `next/previousResult`
  wrap. The current hit is tracked by (page, charIndex) so its row survives
  insertions of later batches and re-runs after rotation. `highlightRevision`
  bumps on every change; `searchHighlights(page)` excludes the current hit,
  which `currentResultRects(page)` returns separately.
* **Bookmarks** need a library book. Default title: the outline entry
  containing the page, else "Page N". `currentPageBookmarked` considers both
  pages of a double spread; toggling removes bookmarks on either page.
* **Links**: cached per page (cleared on rotation/document change); internal
  links navigate with history, external links only emit
  `externalLinkRequested(uri)` — the reader never opens URLs. PDF JavaScript
  is never executed (the PDF layer does not run it).
* **Selection** is per page, by character index (`charIndexAt` with tolerance
  0.02, `textRects`, `text`); `copySelection` writes to
  `QGuiApplication::clipboard()`.
* **Persistence**: a 1000 ms single-shot timer is restarted by page, layout,
  zoom, rotation and cover changes; close and the destructor save
  immediately. Each save emits `progressSaved(libraryId, page, pageCount)`.

## Threading
Everything in this module runs on the GUI thread except: the open worker
(`QtConcurrent`, touches only its own `OpenResult`), PDFium work inside
`PdfRenderer`/`PdfSearchEngine` (their own pools; results are delivered to the
GUI thread), and `PdfImageProvider::requestImageResponse` (QML loader
threads; touches only the mutex-protected registry and posts everything else to
the renderer's thread).

## Tests
* `reader_logic_tests` (GoogleTest): ReadingLayout in all modes/cover modes for
  0..25 pages, boundaries, clamping, cross-layout next/previous;
  NavigationController boundaries in single/double, history back/forward and
  the 100-entry cap; ZoomController steps, clamping, fit modes, actual size;
  OutlineModel and SearchResultsModel.
* `tst_readercontroller` (Qt Test): open valid/invalid/superseded, password
  flow, library open/missing files, navigation in single and double layouts
  with instant navigation and with the AnimationController on a manual clock,
  layout/rotation changes, search, bookmarks, links, selection + clipboard,
  progress save/restore, PageManager renders, PdfImageProvider id parsing and
  image round trips.
