# Module: app (application shell, icons, resources)

Files: `app/` (`main.cpp`, `Application.{h,cpp}`, `AppState.{h,cpp}`,
`CaptureScript.{h,cpp}`, `flipx.rc`, `flipx_version.h.in`, `Info.plist.in`,
`CMakeLists.txt`), `resources/icons/*.svg`, `tools/icongen/`.

The shell owns no reading logic. It creates every service in dependency
order, wires them together, exposes them to QML, loads `FlipX/Main.qml`,
runs the event loop and tears everything down in reverse order.

## Command line

```
FlipX [options] [file.pdf]
  --capture <dir>         scripted screenshots into <dir>, then quit (see below)
  --capture-size <WxH>    window size for --capture (default 1440x900)
  --reset-settings        restore every preference and keyboard shortcut
  --software              Qt Quick software renderer (no GPU, no page curl)
  -h/--help, -v/--version
```

A `file://` URL is accepted as the positional argument. Exit codes: 0 normal,
1 the UI could not be loaded or graphics failed, 2 bad command line or a
capture run with missing images, 3 capture watchdog expired.

## Startup sequence

1. `main()`: organisation `FlipX`, domain `flipx.app`, application `FlipX`,
   version `PROJECT_VERSION` (compile definition `FLIPX_VERSION`).
   `QApplication` (widgets are needed for `QMessageBox` and the native dialog
   fallback), window icon `:/flipx/icons/flipx-app.svg`,
   `Logger::install(AppPaths::logsDir())`, `QCommandLineParser`,
   `QQuickStyle::setStyle("Basic")`.
2. `Application::run()`:
   1. `PlatformServices` (needed for the PDFium version) and startup log:
      FlipX version, Qt runtime/build version, OS/kernel/CPU, PDFium version,
      data dir, log file, startup file, capture mode.
   2. **Storage**: `DatabaseManager::open(AppPaths::databasePath())`.
      On failure: the error is logged, `AppState.databaseError` is set, the
      settings use `InMemorySettingsStore` (defaults, nothing persisted) and
      the repositories run on a private `:memory:` database with the same
      schema so importing and reading still work for the session.
   3. **Settings**: `AppSettings::load()`; `--reset-settings` calls
      `resetToDefaults()` and `resetShortcuts()`.
   4. **Graphics** (before any window exists):
      `--software` or `Settings.forceSoftwareRendering` ->
      `QQuickWindow::setGraphicsApi(Software)`. Otherwise the default RHI
      backend (Direct3D 11 on Windows, Metal on macOS, OpenGL - or Vulkan
      via `QSG_RHI_BACKEND` - on Linux) with MSAA from
      `animationQuality`: high 4, medium 2, low 0 samples
      (`QSurfaceFormat::setDefaultFormat`; takes effect at the next start).
   5. **Services**: `PdfRenderer` (threads = `renderThreads`),
      `PageTextureCache` (`textureCacheMB`), `DocumentRegistry`,
      `ReaderController` (all dependencies), `LibraryManager` (sort from
      settings), `RecentBooksManager`, `ImportController`, `PageTurnSound`
      (enabled/volume/name from settings), `AppState`.
   6. **Wiring** (all on the GUI thread):
      * `renderThreads` / `textureCacheMB` apply live.
      * Sound follows `soundEnabled` / `soundVolume` / `soundName` live.
      * Page-turn sound, one per turn (debounced 90 ms): on
        `animation.turnStarted` (at `animation.speed`), on
        `animation.turnCompleted` when the controller is instant, and - since
        with animations off the reader navigates without the controller - on
        adjacent page changes (+-1 spread) in paged layouts when
        `Reader.animationsEnabled` is false. Continuous scrolling is silent.
        No sound in capture mode.
      * `Reader.progressSaved` -> `Library.refreshEntry(id)` + `Recent.refresh()`;
        `Reader.documentOpened` -> same for the opened book.
      * Imports refresh the library (coalesced 150 ms while a batch runs, full
        refresh on `finished`); removing a book refreshes Recent.
      * `Settings.librarySort` <-> `Library.sortMode` kept in sync.
      * `PlatformServices.fileOpenRequested` (macOS Finder / Dock, installed
        as an application event filter) -> `App.openPath`.
      * Theme changes (`Settings.theme`, system dark mode) ->
        `PlatformServices::applyWindowTheme(window, dark)`.
      * `aboutToQuit` -> `Reader.saveProgress()`.
   7. **QML registration** (module `FlipX.Backend 1.0`) - see below.
   8. **Load**: `engine.addImageProvider("flipx", new PdfImageProvider(registry,
      renderer, cache))`, `engine.loadFromModule("FlipX", "Main")` (static
      plugin imported with `Q_IMPORT_QML_PLUGIN(FlipXPlugin)`). If no root
      object is created, or it is not a `QQuickWindow`, the QML errors are
      logged, a message box shows the first errors and the log path, and the
      process exits with code 1 (no message box in capture mode).
   9. **Window**: `sceneGraphInitialized` (render thread) reads
      `rendererInterface()->graphicsApi()` and reports it on the GUI thread
      to `PlatformServices::setGraphicsInfo(name, hardware)` with the names
      "Direct3D 11", "Direct3D 12", "Vulkan", "Metal", "OpenGL", "Software",
      ...; the software renderer also sets `Reader.curlAvailable = false`.
      `sceneGraphError` -> log, `PlatformServices::setGraphicsError(msg)`,
      `Settings.forceSoftwareRendering = true` (next start falls back to
      software; QML can show `Platform.graphicsError`), and a dialog offering
      "Restart in software mode" (relaunches with `--software` and the open
      file) or "Quit".
   10. Startup file (not in capture mode): `App.openPath(file)` on the first
       event-loop iteration.
3. **Shutdown** (`~Application`, while `QApplication` is alive):
   capture script, QML engine (window and every QML object), then AppState,
   sound, reader, importer (waits for a running import), recent, library,
   platform; then renderer (waits for its workers), texture cache, registry;
   then settings, repositories, settings store and finally the database.

## QML API (module `FlipX.Backend 1.0`)

Singletons (`qmlRegisterSingletonInstance`, owned by `Application`):

| QML name   | C++ type             |
|------------|----------------------|
| `Settings` | `AppSettings`        |
| `Reader`   | `ReaderController`   |
| `Library`  | `LibraryManager`     |
| `Recent`   | `RecentBooksManager` |
| `Importer` | `ImportController`   |
| `Platform` | `PlatformServices`   |
| `Sound`    | `PageTurnSound`      |
| `App`      | `AppState`           |

Creatable: `PageCurlItem`. Uncreatable (reached through `Reader`):
`AnimationController`, `ZoomController`, `OutlineModel`,
`SearchResultsModel`, `BookmarkModel`, `PageImageSource`.
Enums only: `Turn` (`flipx::turn` namespace: `Turn.Forward`, ...).
Image provider: `image://flipx/...` (`PdfImageProvider`).

Icons: `qrc:/flipx/icons/<name>.svg` (resource prefix `/flipx`, base
`resources/`), see "Icons" below.

### AppState (`App`)

| Member | Kind | Meaning |
|--------|------|---------|
| `databaseError` | string property | non-empty when the library database could not be opened; settings are defaults and are not saved this session |
| `startupFile` | string property | absolute path from the command line ("" if none) |
| `captureMode` | bool property | `--capture` run; QML should avoid modal first-run UI, animations that never settle, etc. |
| `openingFile` | bool property | a file passed to `openFile` is being imported before it opens |
| `requestScreen(name)` | signal | `"library"`, `"reader"` or `"settings"`; **Main.qml must switch to that screen** |
| `openFile(url)` | invokable | local file URL (or path given as URL); imports into the library if needed, then opens it in the reader and emits `requestScreen("reader")` |
| `openPath(path)` | invokable | same for a local path |
| `quit()` | invokable | saves the reading position and quits (queued) |

Opening rules: a file already in the library opens with
`Reader.openDocument(id)`. Otherwise, if it looks like a PDF, it is imported
through `ImportController` and opened once `imported` reports it; if the
import fails, it is opened directly with `Reader.openPath` (the reader shows
its precise error, or reads it without library tracking). Paths that are not
importable PDFs go straight to the reader for the same reason. Remote URLs are
ignored (logged). QML should route every "open" gesture (command line, drag
onto the reader, File > Open) through `App.openFile`.

## Capture mode (developer verification)

`FlipX --capture <dir> [--capture-size 1440x900] [book.pdf]`

Starts on the first `frameSwapped` of the main window (fallback timer 5 s),
then runs QTimer-driven steps; each step has an action, a readiness
condition polled every 50 ms (usually "stable for N polls"), a timeout and a
settle delay, and is logged (`lcApp`) and written to
`<dir>/capture-report.txt`. A 240 s watchdog aborts the run (exit 3).

| File | Step |
|------|------|
| `01-library.png` | `App.requestScreen("library")` |
| (open) | `App.openPath(pdf)`; wait until `Reader.documentOpen` and not loading (45 s); password-protected files are cancelled and reported |
| `02-reader-double.png` | `requestScreen("reader")`, layout `double`, fit page, page 3 for books with > 6 pages; wait until the renderer is idle and the visible pages are in the texture cache |
| `03-turn-15/35/50/70/90.png` | manual clock, `Reader.next()`, `animation.advance()` in 2 ms steps until `modelProgress` reaches 0.15, 0.35, 0.5, 0.7, 0.9 |
| `04-after-turn.png` | `finishNow()`, pages rendered |
| `05-back-turn.png` | `Reader.previous()`, advanced to progress ~0.4 |
| `06-single.png` | layout `single` |
| `07-single-turn.png` | single-page forward turn at model progress 0.5 |
| `08-continuous.png` | layout `continuous` |
| `09-dark.png`, `10-sepia.png` | `Settings.theme` = dark / sepia on the double-page reader; the user's theme is restored right after |
| `11-settings.png` | `App.requestScreen("settings")` |
| `12-library-shelf.png` | `App.requestScreen("library")` after the book was opened (only with a PDF) |

Afterwards the user's theme, the book's layout and reading position are
restored (also if the run is aborted), the reader screen (or library) is
requested again and the app quits with 0 (all images written) or 2.
Without a PDF, steps 02-08 are skipped. With the software renderer the reader
navigates instantly, so the turn frames show the finished turn (noted in the
report). Capture mode never plays sounds and never shows message boxes.

Contract for QML: handle `App.requestScreen(name)` for the three names, and
keep screens free of blocking dialogs when `App.captureMode` is true.

## Icons

`resources/icons/` holds 49 line icons on a 24x24 grid (stroke `#000000`,
width 1.75, round caps/joins, `fill="none"` except `bookmark-filled`); QML
recolours them (e.g. `ColorOverlay`/`MultiEffect` or `IconImage.color`).
Names: logo, import, search, bookmark, bookmark-filled, settings, grid, list,
chevron-left/right/down/up, first-page, last-page, zoom-in, zoom-out,
fit-page, fit-width, fullscreen, fullscreen-exit, page-single, page-double,
page-scroll, thumbnails, contents, close, more, trash, folder, rotate, copy,
sun, moon, library, text-select, link, info, warning, sort, check, volume,
file-missing, book, play, back, forward, edit, plus, minus. `logo` is the
FlipX mark: an open book whose right page curls at the lower corner.

`flipx-app.svg` (1024 grid) is the full-colour application icon: copper tile
(`#B46A3C` gradient) with a warm-paper open book whose lower-right corner
curls; `flipx-app-small.svg` (32 grid, pixel-aligned, no text lines) is used
for 16-32 px renditions.

### flipx_icongen (tools/icongen)

Host tool (Qt Core/Gui/Svg, console, no window). Built from
`app/CMakeLists.txt` with
`add_subdirectory(tools/icongen ${CMAKE_BINARY_DIR}/tools/icongen)`; a custom
command regenerates `${CMAKE_BINARY_DIR}/generated/icons/` whenever the tool
or the SVGs change:

* `flipx.ico` - written by the tool itself (no qico plugin): ICONDIR +
  ICONDIRENTRY table; 16, 20, 24, 32, 40, 48, 64 px as 32-bit BGRA DIBs with
  a 1-bpp AND mask, 128 and 256 px as PNG streams. The tool re-parses and
  validates the container before writing it (`--verify <ico>` does the same
  for any file).
* `flipx-<N>.png` for N = 16, 20, 22, 24, 32, 40, 48, 64, 128, 256, 512, 1024
  (used by the Linux install rules in `cmake/FlipXPackaging.cmake`).
* `flipx.iconset/icon_<N>x<N>[@2x].png` for `iconutil` (macOS builds turn it
  into `flipx.icns`, bundled as `MACOSX_BUNDLE_ICON_FILE`).
* `hicolor/<N>x<N>/apps/flipx.png` and `hicolor/scalable/apps/flipx.svg`.

Sizes below 64 px are rendered at 4x and area-downsampled so thin strokes do
not vanish. `--sheet <out.png> [--cell 16,24,48] <svg...>` renders a contact
sheet of line icons for visual review.

When cross-compiling set `FLIPX_ICONGEN_EXECUTABLE` to a host build of the
tool. On Windows the custom command prepends Qt's bin directory to `PATH`.

### Windows resources

`app/flipx.rc`: `IDI_ICON1 ICON "flipx.ico"` (found through the resource
include path `generated/icons`) and a `VERSIONINFO` block whose numbers and
strings come from `flipx_version.h` (configured from `PROJECT_VERSION`).

### macOS bundle

`Info.plist.in` (configured through the `MACOSX_BUNDLE_*` target properties):
bundle id `app.flipx.FlipX`, `NSHighResolutionCapable`, category Books,
`CFBundleDocumentTypes` for `com.adobe.pdf` with role Viewer and rank
Alternate. The `.icns` is produced with `iconutil` only when building on
macOS (not tested on this Windows build machine).
