# Third-party software in FlipX

FlipX's own code is MIT-licensed (see `LICENSE`). Binary distributions also contain
the components below. Each is **dynamically linked** and ships with its license text.
Third-party code is never mixed into `src/`.

## Runtime components

| Component | Used for | License | Notes |
|---|---|---|---|
| **Qt 6** (Core, Gui, Quick, Qml, QuickControls2, Widgets, Multimedia, Sql, Concurrent, Svg, ShaderTools at build time) | UI, rendering (RHI), SQLite driver, audio | GNU LGPL v3 (and GPL v2/v3, commercial) | Dynamically linked. Users may replace the Qt libraries, which satisfies LGPL relinking. Source: https://download.qt.io/ or https://code.qt.io. The license text is installed as `licenses/qt/LICENSE.LGPL3`. |
| **PDFium** 160.0.8193.0 | PDF parsing and rendering | BSD-3-Clause; parts Apache-2.0 | Prebuilt from bblanchon/pdfium-binaries (MIT packaging scripts). See `third_party/pdfium/README.md`. |
| PDFium bundled libraries: FreeType, HarfBuzz, ICU, libjpeg-turbo, libpng, zlib, LittleCMS, OpenJPEG, Abseil, AGG 2.3, fast_float, simdutf, Highway, dragonbox, llvm-libc | inside `pdfium.dll` / `libpdfium.*` | FTL/GPLv2, MIT, Unicode, IJG/BSD, libpng, zlib, MIT, BSD-2, Apache-2.0, AGG, MIT/Apache, MIT/Apache, Apache-2.0/BSD-3, Apache-2.0-LLVM/Boost, Apache-2.0-LLVM | Texts installed under `licenses/pdfium/`. |
| **SQLite** (via Qt's QSQLITE driver) | library and settings database | Public domain | |

### Windows build with the MSYS2 UCRT64 toolchain

The MinGW build of Qt depends on more DLLs from MSYS2, which the packaging step copies next to
`FlipX.exe`: libstdc++/libgcc (GPLv3 with the GCC Runtime Library Exception),
winpthreads (MIT/BSD), ICU (Unicode License), zstd (BSD), brotli (MIT), bzip2 (BSD-like),
double-conversion (BSD-3), FreeType (FTL), HarfBuzz (MIT), graphite2 (LGPL-2.1+/MPL),
GLib (LGPL-2.1+), libffi (MIT), libiconv (LGPL-2.1), gettext/libintl (LGPL-2.1), libpng,
libjpeg-turbo (IJG/BSD-3), SQLite (public domain, used by the QSQLITE plugin), md4c (MIT),
PCRE2 (BSD-3), libb2 (CC0), zlib. All are dynamically linked and replaceable. A Windows
build made with MSVC and the official Qt installer needs only the Qt DLLs and PDFium.

## Build and test only (not distributed)

| Component | License |
|---|---|
| GoogleTest 1.18 | BSD-3-Clause |
| CMake, Ninja | BSD-3-Clause, Apache-2.0 |

## Assets

All icons, the application icon and the page-turn sounds are original to FlipX. The sounds
are synthesised procedurally at runtime (`src/audio/PageTurnSound.cpp`). No third-party fonts
are bundled. FlipX uses the platform's installed fonts with fallbacks.
