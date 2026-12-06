<h1 align="center">FlipX</h1>

<p align="center">
  <strong>An offline desktop PDF reader that turns pages like a real book.</strong><br>
  C++20 · Qt 6 Quick · PDFium · GPU page-curl shaders
</p>

<p align="center">
  <a href="https://github.com/twishamp2024/FlipX/actions/workflows/build.yml"><img alt="Build" src="https://github.com/twishamp2024/FlipX/actions/workflows/build.yml/badge.svg"></a>
  <a href="https://github.com/twishamp2024/FlipX/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/twishamp2024/FlipX"></a>
  <a href="LICENSE"><img alt="License: MIT" src="https://img.shields.io/badge/license-MIT-blue.svg"></a>
  <img alt="C++20" src="https://img.shields.io/badge/C%2B%2B-20-00599C.svg?logo=cplusplus">
  <img alt="Qt 6" src="https://img.shields.io/badge/Qt-6.5%2B-41CD52.svg?logo=qt">
  <img alt="Platforms" src="https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey.svg">
</p>

<p align="center">
  <img src="docs/images/page-turn.gif" alt="A page curling over in FlipX's two-page spread" width="720">
</p>

FlipX presents PDF documents as books. Pages turn with a GPU page-curl animation, and a
library keeps your place in every book. It is written in C++20 with Qt 6 Quick and renders
PDFs with a pinned build of PDFium.

| Library | Reading | Turning a page |
|---|---|---|
| Grid or list shelf, "Continue reading", search, sort, drag-and-drop import | Single, double (with cover handling) and continuous layouts, zoom, rotation, thumbnails, table of contents, bookmarks, search, text selection | Cylinder-curl mesh with lighting, backside shading, fold and flap shadows; drag from a corner or an edge, click, or use the keyboard |

## Contents

- [Download](#download)
- [Screenshots](#screenshots)
- [Features](#features)
- [Keyboard shortcuts](#keyboard-shortcuts-defaults)
- [Building](#building) · [Running](#running) · [Tests](#tests) · [Packaging](#packaging)
- [Platform status](#platform-status) · [Known limitations](#known-limitations)
- [Architecture](#architecture) · [Roadmap](#roadmap)
- [Contributing](#contributing) · [License](#license)

## Download

Prebuilt packages are attached to each [GitHub release](https://github.com/twishamp2024/FlipX/releases/latest):

| Platform | Package | How to run |
|---|---|---|
| Windows 10/11 x64 | `FlipX-<version>-windows-x64.zip` | Unzip anywhere and run `FlipX.exe`. No installer or admin rights needed. |
| macOS 12+ (Apple silicon and Intel) | `FlipX-<version>-*.dmg` | Open the DMG and drag FlipX to Applications. The app is not notarized: the first time, right-click it and choose **Open**. |
| Linux x86_64 | `FlipX-<version>-*.AppImage` or `.tar.gz` | `chmod +x FlipX-*.AppImage` and run it. |

Packages are not code signed yet, so Windows SmartScreen may also ask for confirmation. To
build from source instead, see [Building](#building).

## Screenshots

| | |
|---|---|
| ![Library with a "Continue reading" card and the book shelf](docs/images/library.png) | ![Two-page spread mid-turn](docs/images/hero.png) |
| **Library** — shelf, progress, "Continue reading" | **Page curl** — lighting, backside shading, fold shadow |
| ![Dark theme](docs/images/theme-dark.png) | ![Sepia theme](docs/images/theme-sepia.png) |
| **Dark theme** | **Sepia theme** |
| ![Continuous scrolling layout](docs/images/reader-continuous.png) | ![Settings screen](docs/images/settings.png) |
| **Continuous layout** | **Settings** |

The screenshots come from FlipX's own `--capture` tour run on the bundled sample book
(see [Running](#running)).

## Features

**Reading**
- Single-page, two-page spread and continuous layouts.
- Cover handling: auto, cover alone, or no cover.
- Fit page, fit width, actual size and free zoom. Ctrl+wheel zooms around the point under the cursor.
- Rotation in quarter turns, saved per book.
- Table of contents (PDF outline) and page thumbnails.
- Bookmarks with titles; they can be renamed and removed.
- Full-text search: match case, whole word, highlighted results, next/previous result.
- Text selection and copy.
- Internal links. External links open only after a confirmation dialog that shows the real
  target, and only for `http`, `https` and `mailto`.
- Reading history (back/forward) and per-book reading position, layout and zoom.

**Page-curl animation**
- The turning page is a deformed mesh, rendered by custom Qt RHI shaders on Direct3D, Metal,
  Vulkan or OpenGL.
- Shading: lighting from the cylinder normal, a highlight along the crest, a backside washed
  with paper colour, and soft fold and flap shadows.
- Drag-to-turn from corners or edges with a configurable turn threshold. A fast fling completes
  the turn.
- Rapid key presses queue turns (up to three) and speed them up.
- Without GPU rendering (software backend, or the "instant" setting) pages change instantly.
- See [docs/modules/animation.md](docs/modules/animation.md) for the geometry.

**Library**
- Import files or whole folders: drag and drop or the Import button.
- Each book gets a cover image, title and author, and progress.
- Missing files are detected and can be located again.
- Recently read books appear under "Continue reading".

**Settings**
- Appearance: light, sepia, dark or system theme; accent colour; reading background; density.
- Reading: default layout and zoom, page spacing, shadows, cover mode, full-screen behaviour.
- Animation: on/off, speed, quality, drag and corner interaction, threshold.
- Audio: optional page-turn sound and volume.
- Performance: cache size, render threads, background pre-rendering, software rendering.
- Shortcuts: every shortcut can be remapped.

**Security.** PDFs are treated as untrusted input:
- The PDFium build has no V8 or XFA, and FlipX creates no form-fill environment, so PDF
  JavaScript can never run.
- Launch and remote-GoTo actions are ignored.
- Render sizes are capped (8192 px per edge, 40 MP).
- Parsing runs behind a single PDFium lock with per-document cancellation.

## Keyboard shortcuts (defaults)

| Action | Keys |
|---|---|
| Open a PDF | Ctrl+O |
| Search | Ctrl+F |
| Toggle bookmark | Ctrl+B |
| Zoom in / out | Ctrl++ (also Ctrl+=) / Ctrl+- |
| Previous / next page | Left, PgUp, Backspace / Right, PgDown, Space |
| First / last page | Home / End |
| Full screen | F11 |
| Close panel, leave full screen | Esc |
| Single / double page | Ctrl+L |
| Thumbnails / contents | Ctrl+T / Ctrl+Shift+O |

## Building

### Requirements

| | Version | Notes |
|---|---|---|
| C++ compiler | C++20 | GCC 12+, Clang 15+, MSVC 2022 |
| Qt | 6.5 or newer (developed with 6.11.2) | Modules: Core, Gui, Qml, Quick, QuickControls2, Widgets, Multimedia, Sql (SQLite), Concurrent, Svg, ShaderTools |
| CMake | 3.24+ | |
| Ninja | any recent | used by the presets |
| GoogleTest | 1.12+ | tests only (`-DFLIPX_BUILD_TESTS=OFF` to skip) |
| PDFium | chromium/8193 | **downloaded automatically** at configure time (see below) |

**PDFium** comes from the [bblanchon/pdfium-binaries](https://github.com/bblanchon/pdfium-binaries)
prebuilts. The release tag and the SHA-256 of each platform archive are pinned in
[third_party/pdfium/pdfium.lock.cmake](third_party/pdfium/pdfium.lock.cmake). Configure
downloads and verifies the archive for your platform into `third_party/pdfium/<platform>/`, and a
digest mismatch fails the configure. To use a local copy (offline builds), pass
`-DFLIPX_PDFIUM_ROOT=<dir containing include/ and lib/>`. PDFium is never taken from the system.

### Windows (MSYS2 UCRT64, the verified toolchain)

```bash
# in an MSYS2 UCRT64 shell, once:
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,gtest,qt6-base,qt6-declarative,qt6-multimedia,qt6-shadertools,qt6-svg,qt6-tools}
```

```sh
cmake --preset windows-mingw-release
```

```sh
cmake --build --preset windows-mingw-release
```

```sh
ctest --preset windows-mingw-release
```

If the MSYS2 `bin` directory is not on `PATH`, add a git-ignored `CMakeUserPresets.json`:

```json
{
  "version": 6,
  "configurePresets": [{
    "name": "local-mingw-release", "inherits": "windows-mingw-release",
    "environment": { "PATH": "C:/msys64/ucrt64/bin;$penv{PATH}" }
  }],
  "buildPresets": [{ "name": "local-mingw-release", "configurePreset": "local-mingw-release" }]
}
```

MSVC: `cmake --preset windows-msvc-release -DCMAKE_PREFIX_PATH=<Qt>/msvc2022_64`, run from a
Developer prompt. It needs the Windows SDK.

### macOS

```bash
cmake --preset macos-release -DCMAKE_PREFIX_PATH=$HOME/Qt/6.8.3/macos
```

```bash
cmake --build --preset macos-release
```

This builds a universal binary (arm64 + x86_64), deployment target macOS 12.

### Linux

```bash
cmake --preset linux-release -DCMAKE_PREFIX_PATH=$HOME/Qt/6.8.3/gcc_64
```

```bash
cmake --build --preset linux-release
```

## Running

```sh
build/windows-mingw-release/FlipX.exe [file.pdf]
```

| Option | Effect |
|---|---|
| `--data-dir <dir>` | keep the library, settings, caches and logs in `<dir>` (portable use, testing) |
| `--software` | software renderer: no GPU, pages change instantly |
| `--reset-settings` | restore all preferences and shortcuts |
| `--capture <dir> [file.pdf]` | developer verification: scripted UI tour that saves screenshots (library, reader, curl frames at 15/35/50/70/90 %, backward turn, single page, continuous, dark, sepia, settings, shelf) and a report, then quits |

A sample book for trying the reader can be generated with the bundled tool. It needs no
binary files in the repository:

```sh
build/windows-mingw-release/flipx_samplebook.exe sample.pdf
```

## Tests

`ctest` runs 166 tests: 168 registered, 2 disabled.

| Area | What is covered |
|---|---|
| PDF | Open, metadata, password handling (RC4 fixtures), outline, links, text, search, rotation, corrupt and truncated files, renderer concurrency and cancellation |
| Storage | Schema migrations v0→v2 with rollback, repositories, settings |
| Animation | Curl geometry (constraint, deformation, mesh order, axis splitting, shadows), controller state machine (drag, fling, cancel, queueing, reversal), texture cache, gestures, and a GPU render test of the page-curl item |
| Reader | Layouts and spreads, navigation and history, zoom, controller integration |
| Library | Import, de-duplication by content fingerprint, recent books, metadata |
| Audio and platform | Sound synthesis, URL safety, file-open events |

The two disabled tests are timing benchmarks (`PdfDocumentTest.OpenLargeDocumentTiming` and
`OpenHeavyContentTiming`). They depend on machine speed, so they are not used as pass/fail
gates. Run them with `--gtest_also_run_disabled_tests`.

Test PDFs are generated in code by `tests/common/PdfFixtureBuilder`, so the repository holds no
binary fixtures.

## Packaging

```sh
cmake --install build/windows-mingw-release --prefix dist/FlipX
```

```sh
cd build/windows-mingw-release; cpack
```

| Platform | Output | Notes |
|---|---|---|
| Windows | ZIP; Inno Setup installer if `iscc` is found | Qt deployed with windeployqt; the MinGW runtime DLLs (including those of Qt plugins) are resolved and copied; PDFium DLL included; `.pdf` "Open with" registration in the installer. ZIP: about 57 MB, 146 MB unpacked. The installer was not built here (Inno Setup is not installed). |
| macOS | DMG (DragNDrop) | `macdeployqt` app bundle; not signed or notarized |
| Linux | TGZ; AppImage via `packaging/linux/build-appimage.sh` (linuxdeploy) | `.desktop` and AppStream metadata included |

## Platform status

| Platform | Status |
|---|---|
| Windows 11 x64, MSYS2 UCRT64 GCC 16 + Qt 6.11.2, Direct3D 11 | **Built, tested and run by the author.** All tests pass; UI verified with the capture tour. The packaged ZIP was extracted and its capture tour run with a `PATH` holding only `C:\Windows` (no MSYS2 or Qt): 16 screenshots, library database working. Also built, tested and packaged in CI. |
| Windows, MSVC | Configuration provided; **not built yet** (no Windows SDK on the development machine). |
| macOS 12+ (universal) | **Built, tested and packaged in CI** (macos-15, Qt 6.8). Not yet run interactively on a Mac. |
| Linux x64 | **Built, tested and packaged in CI** (ubuntu-24.04, Qt 6.8; tarball and AppImage). Not yet run interactively on a Linux desktop. |

CI ([.github/workflows/build.yml](.github/workflows/build.yml)) builds, tests and packages on all
three platforms for every push, and publishes a release when a `v*` tag is pushed. CI runners
have no GPU, so there the page-curl rendering test falls back to the software scene graph and
skips its curl checks; it runs in full on Windows with Direct3D 11.

## Known limitations

- **PDF forms** are displayed but cannot be filled in. Annotations cannot be created or edited.
  Neither is planned for 1.0.
- **Text selection** works per page; a selection cannot span two pages.
- **Scanned PDFs** without a text layer cannot be searched or selected (no OCR).
- **Page-curl rendering** needs a GPU RHI backend. With the software backend
  (`--software`, or when no GPU driver is available) pages change instantly.
- The threaded Qt Quick render loop paces QML animations by the display's vsync. For a window
  that is not composited on screen, such as one launched from a background session, colour
  transitions can freeze mid-way, so `--capture` uses the basic render loop. This was not
  observed in normal interactive use, but it was only tested on one machine.
- macOS and Linux builds pass CI but have not been run interactively yet (see above).
  Packages are not code signed or notarized.
- On macOS, packaging needs a source path without spaces: Qt's deploy script passes the
  `-qmldir` option unquoted. (Windows works around this with its own deploy script.)

## Architecture

Static libraries under `src/`, each with a design note in `docs/modules/`:

| Module | Contents |
|---|---|
| `core` | Result/Error, AppPaths, logging, AppSettings |
| `pdf` | `IPdfDocument` and the PDFium implementation, renderer thread pool, search, outline, text |
| `storage` | SQLite DatabaseManager with versioned migrations, repositories |
| `animation` | PageCurlEngine (geometry), AnimationController (state machine), GestureController, PageTextureCache, PageCurlItem (scene graph and shaders) |
| `reader` | ReaderController, NavigationController, ReadingLayout, ZoomController, PageManager, image provider, models |
| `library` | LibraryManager, RecentBooksManager, ImportController, BookMetadata |
| `platform`, `audio` | OS integration (theme, file-open events, URL safety), page-turn sound |

The QML UI (`qml/`) is a static QML module (`FlipX`) with screens, components and a theme
singleton. The application (`app/`) wires the services and exposes them to QML as
`FlipX.Backend` singletons.

## Roadmap

1. Run the macOS and Linux builds on real desktops and fix platform-specific issues.
2. Code signing: Authenticode, Apple notarization.
3. Selections that span pages; annotation highlights saved per book.
4. Optional OCR for scanned books.
5. Reading statistics; collections and tags in the library.
6. Accessibility pass with screen readers on all three platforms.
7. Right-to-left book support (spine on the right, mirrored turns).

## Contributing

Bug reports, ideas and pull requests are welcome. Please read
[CONTRIBUTING.md](CONTRIBUTING.md) first; it covers the build setup, code style, tests and how
to report issues. Security problems go through [SECURITY.md](SECURITY.md), not public issues.
Everyone taking part is expected to follow the [Code of Conduct](CODE_OF_CONDUCT.md).

Changes between releases are recorded in [CHANGELOG.md](CHANGELOG.md).

## License

FlipX is released under the [MIT License](LICENSE).

Binary distributions bundle dynamically linked third-party components (Qt under the LGPL v3,
PDFium under BSD-3-Clause, and others). Their licences are listed in
[THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
