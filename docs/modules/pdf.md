# PDF engine (`src/pdf`, target `flipx_pdf`)

The PDF module turns PDF files into everything the reader needs: page geometry,
rasterised pages, text, search hits, links, the outline and metadata. It is the
only module that talks to PDFium. No PDFium type appears in a public header;
`FlipX::PDFium` is a PRIVATE dependency of `flipx_pdf`.

```
public API                         private backend (src/pdf/pdfium/)
------------------------------     -------------------------------------------
PdfTypes.h       value types       PdfiumLibrary     init/destroy + global lock
IPdfDocument.h   interface+factory PdfiumDocument    IPdfDocument on PDFium
PdfRenderer      async raster pool PdfPageGeometry   page space <-> normalized
PdfSearchEngine  async search      PdfTextExtractor  FPDF_TEXTPAGE operations
                                   PdfOutlineParser  bookmarks, dests, actions
                                   PdfDocumentFactory.cpp  open / looksLikePdf
```

## Threading model

**PDFium is not thread-safe, not even across documents.** Different
`FPDF_DOCUMENT`s share unsynchronised globals (font manager and font cache,
`CPDF_ModuleMgr`, codec caches, the FreeType instance, the last-error value).
So there is exactly one process-wide `std::mutex`
(`PdfiumLibrary::engineMutex()`), and every PDFium call in FlipX happens while
a `PdfiumLock` (RAII) is held. The lock isn't recursive; taking it twice on one
thread asserts in debug builds. It is leaked on purpose so it outlives static
destructors.

* `IPdfDocument` methods can be called from any thread. Each one takes the
  lock for the shortest possible time. Work that doesn't touch PDFium happens
  outside it: argument validation, allocating and clearing the `QImage`,
  mapping rects into normalized space, building `QString`s.
* Long work belongs on worker threads. `PdfRenderer` and `PdfSearchEngine` do
  this, so the GUI thread never waits on the lock for long.
* Lock order: the renderer's internal mutex is never held while calling into a
  document, and nothing is locked while holding the PDFium lock. That rules out
  deadlocks.

### Library lifetime

`PdfiumLibrary::acquire()` returns a `std::shared_ptr` and keeps only a
`weak_ptr` statically. PDFium is initialised (`FPDF_InitLibraryWithConfig`,
config version 2, no V8/XFA) when the first user appears, and destroyed
(`FPDF_DestroyLibrary`) when the last one goes away. Every `PdfiumDocument`
holds a reference, declared as its *first* member so it's destroyed *last*,
after `FPDF_CloseDocument`. An instance counter guards against a race where
`acquire()` runs while the previous instance is being destroyed. Files that
fail the cheap pre-checks (missing, directory, empty, no `%PDF-` header) never
initialise PDFium at all.

## Opening (`PdfDocumentFactory::open`)

1. Pre-checks without PDFium: empty path or missing file gives `FileNotFound`;
   a directory or unreadable file gives `FileUnreadable`; an empty file or one
   with no `%PDF-` in the first 1024 bytes gives `InvalidFormat`. Random files
   never reach the parser.
2. `FPDF_LoadCustomDocument` with an `FPDF_FILEACCESS` whose `m_GetBlock`
   reads from a `QFile` that stays open (unbuffered) for the document's
   lifetime. This handles Unicode paths on Windows and doesn't load the whole
   file into memory. `m_GetBlock` is only ever called by PDFium, so always
   under the lock: the `QFile` is never accessed concurrently.
3. Errors from `FPDF_GetLastError` are mapped as follows:

   | PDFium error | ErrorCode |
   |---|---|
   | `FILE` | `FileNotFound` if the file vanished, otherwise `FileUnreadable` |
   | `FORMAT`, `PAGE` | `InvalidFormat` |
   | `PASSWORD` | `PasswordRequired` (no password given) or `IncorrectPassword` |
   | `SECURITY` | `UnsupportedSecurity` |
   | anything else | `Unknown` |
   | 0 pages | `InvalidFormat` |

   The password is passed as UTF-8; PDFium also tries the Latin-1 form.
4. Page geometry is cached for every page. `FPDF_GetPageSizeByIndexF` gives
   the size *including* `/Rotate`, i.e. the **displayed** size, which is what
   `PdfPage::sizePoints` must hold. The test
   `PdfDocumentTest.PageSizesIncludingMixedAndRotated` verifies this: a
   612x792 page with `/Rotate 90` reports 792x612. Broken or non-finite
   boxes fall back to US Letter.
5. `intrinsicRotation` (`/Rotate`) can only be read from a loaded page, and
   `FPDF_LoadPage` parses the content stream. Measured cost: about 0.1 ms per
   ordinary text page (1500 pages in about 180 ms), proportional to content
   size (about 9 ms for a 320 KB vector page). PDFium's public API has no
   cheaper way to get it, and the field must be exact, so it's paid once at
   open. The first `kPageCacheSize` pages loaded this way stay in the LRU,
   since they are rendered right after opening. Run the manual benchmarks with
   `--gtest_also_run_disabled_tests --gtest_filter=*Timing*`.
6. Metadata comes from `FPDF_GetMetaText` (UTF-16LE, capped at 64 KB per
   value). PDF dates (`D:YYYYMMDDHHmmSSOHH'mm'`, every field after the year
   optional, `Z`, `+`, `-` and a missing zone all handled) are parsed by
   `parsePdfDate`. Also read: `FPDF_GetFileVersion`, and
   `encrypted = FPDF_GetSecurityHandlerRevision(doc) != -1`.

## Coordinates: one helper (`PdfPageGeometry`)

All public rects and points use *normalized displayed space*: [0,1]², origin
top-left of the page as shown after intrinsic `/Rotate` **and** the view
rotation. `PageGeometry` is the single place that converts between this space
and PDF page space.

It builds an exact affine transform from PDFium itself. Three corners of the
page's own box (`FPDF_GetPageBoundingBox`) go through `FPDF_PageToDevice` for
a virtual square device of 2^20 px with the requested rotation. This gives
exactly the matrix PDFium uses to render (crop box offset, `/Rotate` and view
rotation included). Since the probes are box corners, their device
coordinates always lie in [0, 2^20], so hostile box offsets can't overflow
PDFium's `int` outputs. Rounding error is about 1e-6 of the page. The inverse
(`toPage`) serves `charIndexAt`. Links, text rects, `charIndexAt` and search
rects all go through this helper. Rect results are clipped to [0,1]².

## Rendering (`renderPage`)

* The size is checked first: non-positive sizes, more than 16384 px per side,
  or more than 256 MP give `RenderFailed`. A bad index gives `OutOfRange`.
* A `QImage` is allocated and filled with the background *outside* the lock.
  `QImage::Format_ARGB32` is BGRA in memory on little-endian machines, which
  is exactly `FPDFBitmap_BGRA`. `FPDFBitmap_CreateEx` wraps the image's own
  bits with `stride = bytesPerLine()`, so PDFium renders in place and nothing
  is copied. PDFium writes straight (non-premultiplied) alpha. With an opaque
  background every pixel is opaque, so the image is *reinterpreted* (no copy)
  as `Format_ARGB32_Premultiplied`. Only translucent backgrounds need a real
  conversion. A `static_assert` documents the little-endian assumption.
* Progressive rendering: `FPDF_RenderPageBitmap_Start` and `_Continue` with an
  `IFSDK_PAUSE` whose `NeedToPauseNow` returns true once the
  `CancellationToken` is cancelled. Cancellation therefore interrupts long
  pages mid-render and returns `Cancelled`. The token is also checked before
  and after.
* Flags: `FPDF_ANNOT` (appearance streams only), plus `FPDF_LCD_TEXT` and
  `FPDF_GRAYSCALE` per options, plus `FPDF_NO_NATIVETEXT`. PDFium applies the
  rotation `rotate = viewRotation`, on top of the intrinsic `/Rotate` it
  already applies.
* **No form-fill environment and no JavaScript.** `FPDFDOC_InitFormFillEnvironment`
  is never called, nor is any `FORM_*`/JS API, and the PDFium build has no
  V8.

## Page / text-page cache

A small LRU (`kPageCacheSize = 4`) of `FPDF_PAGE`, each with a lazily loaded
`FPDF_TEXTPAGE`, keeps selection drags, hit-testing and search from parsing a
page again on every call. It is only touched with the lock held. Entries are
freed on eviction and in the destructor, which takes the lock.

## Text (`PdfTextExtractor`)

This is a thin layer over `FPDFText_*`, always used with the lock held, on
borrowed handles. Character indices are PDFium text-page indices, which
include the spaces and `\r\n` PDFium synthesises.

* `text(start, count)` clamps the range; a negative count means "to the end".
  Output is UTF-16.
* `charIndexAt` maps the point and a tolerance box into page space, then calls
  `FPDFText_GetCharIndexAtPos`.
* `rects` uses `FPDFText_CountRects`/`GetRect`, maps each rect to normalized
  space, and merges fragments on one line (`mergeLineRects`). Fragments merge
  when they overlap by at least half their thickness across the line and the
  gap along it is no more than one line height. "Along the line" is x for
  combined rotations 0/180 and y for 90/270.
* `find` uses `FPDFText_FindStart` with `FPDF_MATCHCASE` /
  `FPDF_MATCHWHOLEWORD`; the default is case-insensitive. Each hit carries its
  rects and about 40 characters of whitespace-collapsed context on each side.
  Capped at 10,000 hits per page, with a guard against a non-advancing
  search.

## Links and outline (`PdfOutlineParser`)

* Links come from `FPDFLink_Enumerate` (at most 10,000 per page). **The action
  is examined first.** `GoTo` becomes `Internal` with a page index; `URI`
  becomes `External` with `FPDFAction_GetURIPath` (capped at 16 KB, UTF-8 or
  Latin-1, rejected if it contains control characters). Anything else is
  dropped: `Launch`, `GoToR`, `GoToE`, JavaScript and unknown actions. Only a
  link *without* an action has its `/Dest` resolved. The order matters:
  `FPDFLink_GetDest` falls back to the action's `/D`, and for a `GoToR` that
  is a page of *another* file, which would otherwise be reported as an
  internal jump. `UnsafeLinkActionsAreIgnored` covers this. URIs are returned,
  never opened.
* The outline comes from `FPDFBookmark_GetFirstChild` / `GetNextSibling`,
  resolved the same way (action first, then dest). It's bounded at depth 64
  and 20,000 nodes, and cycles are cut via a visited set of bookmark handles.
  Titles are simplified and capped at 1024 characters. The tree is cached per
  document.

## PdfRenderer

* A private `QThreadPool`. Workers are spawned on demand, up to `maxThreads`
  (default: ideal threads minus 1, clamped to 1..4; settable 1..8). Each
  worker loops, taking the best job: lowest `RenderPriority`, then FIFO by
  sequence number. A worker exits when the queue is empty, or when it's
  surplus after `setMaxThreads` lowered the limit.
* Coalescing: a request matching a queued or running, non-cancelled job (same
  `documentId`, page, pixel size, rotation mod 4) returns that job's id. A
  queued job's priority is raised if the new request is more urgent.
* Cancellation: queued jobs are removed. Running jobs get their
  `CancellationSource` cancelled; PDFium's pause callback picks that up and the
  result is discarded. Results that have already been posted but not yet
  delivered are filtered on the owner thread through an `awaitingDelivery`
  set, so `cancel` always wins.
* Delivery happens via `QMetaObject::invokeMethod(owner, lambda,
  Qt::QueuedConnection)`. Qt drops the event if the renderer is destroyed
  first. Images are moved (implicitly shared), never copied.
* The destructor cancels everything, waits for all workers, then lets
  `~QObject` discard pending events. Document references are released outside
  the internal mutex, because closing a document takes the PDFium lock.
* Rendering happens in `IPdfDocument::renderPage`. With several workers, image
  allocation, clearing and premultiplication overlap with another worker's
  PDFium call.

## PdfSearchEngine

* One worker thread (a single-thread `QThreadPool`), so searches run strictly
  one after another. `start()` cancels the previous search, which still emits
  `finished(id, n, true)`, emits `started` synchronously, then queues the scan.
* Pages are scanned from `startPage` (taken modulo the page count, negatives
  allowed) with wrap-around. Each page with hits produces one `hitsFound`
  batch; every page produces a `progress` update. `finished(id, total,
  cancelled)` comes last. An empty or whitespace-only query, or a missing
  document, finishes asynchronously with 0.
* Everything is delivered on the owner thread. Batches and progress for a
  search that has been cancelled or superseded are dropped, which is checked
  on the owner thread. The destructor cancels and waits.
* `searchAll()` is the synchronous helper: all hits in page order.

## Security summary

* PDF JavaScript is never executed: no V8 in the binary, no form environment,
  no JS or FORM API calls.
* URIs are only returned. `Launch`, `GoToR`, `GoToE` and JS actions are
  ignored.
* Every size and count read from the file is bounded: render size, metadata,
  title and URI lengths, outline depth and node count, links per page, hits
  per page, rects per query.
* `MutatedFilesNeverCrash` opens 150 deterministically corrupted files (byte
  flips, insertions, deletions, truncation) and exercises the whole API on
  every one that opens.

## Tests (`tests/pdf`)

| target | kind | covers |
|---|---|---|
| `tst_pdfdocument` | gtest | open; all invalid inputs and error codes; Unicode path; library lifetime; mixed and rotated page sizes; render (size, ink location, rotation, background, cancel, limits); metadata; text APIs; rects and `charIndexAt` for all 4 rotations; find and searchAll (case, MatchCase, WholeWord, multi-page counts); RC4 encryption (required, wrong, user, owner, empty user password); outline; links (including intrinsic `/Rotate`); unsafe actions; 8-thread stress on 2 documents; mutation fuzzing |
| `tst_pdfinternals` | gtest | `parsePdfDate`, `mergeLineRects`, `PdfiumLibrary`/`PdfiumLock`, fixture xref validity and encryption |
| `tst_pdfrenderer` | QtTest | delivery on the GUI thread, priority order (1 thread, gated fake document), coalescing and priority raise, cancel / cancelDocument / cancelIf / cancelAll, cancel after posting, parallel workers, clamping, `renderFailed`, safe destruction with pending and blocked jobs |
| `tst_pdfsearchengine` | QtTest | streamed batches and progress, wrap-around order, cancel mid-search (made deterministic by holding the PDFium lock), restart supersedes, empty queries, destruction while running |

Test PDFs are generated by `tests/common/PdfFixtureBuilder`, a small PDF 1.4
writer. It produces Helvetica/WinAnsi text, `/Rotate`, the Info dictionary,
the outline, link annotations, and the Standard Security Handler R2 (RC4-40,
algorithms 2/3/4, per-object keys; all strings and streams encrypted, except
the `/Encrypt` dictionary and `/ID`). It writes an exact xref table, so the
repository needs no binary fixtures.
