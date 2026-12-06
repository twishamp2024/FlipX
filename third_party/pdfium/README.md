# PDFium (third-party)

FlipX renders and parses PDF files with [PDFium](https://pdfium.googlesource.com/pdfium/),
Google's PDF engine, the same engine used in Chromium. FlipX never assumes PDFium is
installed on the system. It uses the **prebuilt shared library** published by
[bblanchon/pdfium-binaries](https://github.com/bblanchon/pdfium-binaries), pinned to one
immutable release.

| Item | Value |
|---|---|
| Release tag | `chromium/8193` |
| PDFium version | 160.0.8193.0 |
| Build flags | `pdf_enable_v8=false`, `pdf_enable_xfa=false`, `is_component_build=false` |
| Pin file | [`pdfium.lock.cmake`](pdfium.lock.cmake) (archive names + SHA-256 per platform) |

Because V8 and XFA are compiled out, **embedded PDF JavaScript can never run** in FlipX.
FlipX also never initialises the PDFium form-fill environment.

## How it is obtained

When CMake is configured and `third_party/pdfium/<platform>/include/fpdfview.h` does not
exist, `cmake/PDFium.cmake` downloads `pdfium-<platform>.tgz` and verifies its SHA-256
against `pdfium.lock.cmake`. A mismatch aborts the build. It then extracts the archive to
`third_party/pdfium/<platform>/`. Set `-DFLIPX_FETCH_PDFIUM=OFF` to forbid network access.
To fetch ahead of time, for example on a build machine that is offline later:

```sh
cmake -DFLIPX_PDFIUM_PLATFORM=win-x64  -P cmake/FetchPDFium.cmake   # Windows x64
cmake -DFLIPX_PDFIUM_PLATFORM=mac-univ -P cmake/FetchPDFium.cmake   # macOS arm64 + x86_64
cmake -DFLIPX_PDFIUM_PLATFORM=linux-x64 -P cmake/FetchPDFium.cmake  # Linux x64
```

To use a PDFium tree you built yourself (same layout: `include/`, `lib/`, `bin/`), pass
`-DFLIPX_PDFIUM_DIR=/path/to/pdfium`.

The extracted directories are git-ignored and fully reproducible from the lock file.

## Toolchain notes

* **Windows / MinGW (MSYS2 UCRT64, GCC)**: the archive ships an MSVC import library
  (`lib/pdfium.dll.lib`). GNU ld reads its short-import format directly, and this was verified
  with GCC 16.2. PDFium exposes a pure C API, so no C++ ABI crosses the boundary.
  `pdfium.dll` depends only on system DLLs (KERNEL32, ADVAPI32, GDI32, USER32).
* **Windows / MSVC**: works natively with the same files.
* **macOS**: `libpdfium.dylib` is universal (arm64 + x86_64). It is copied into
  `FlipX.app/Contents/Frameworks` and found through `@rpath`.
* **Linux**: `libpdfium.so` is installed to `lib/` and found through `RPATH=$ORIGIN/../lib`.

## Threading

PDFium is **not thread-safe**, not even across different documents. FlipX funnels every PDFium
call through a single process-wide mutex (see `src/pdf/pdfium/PdfiumLibrary.h`). Rendering still
runs on worker threads, so the UI never waits on PDFium.

## Licenses

PDFium is BSD-3-Clause, and parts are Apache-2.0. The prebuilt also contains FreeType, HarfBuzz,
ICU, libjpeg-turbo, libpng, zlib, LittleCMS, OpenJPEG, Abseil, AGG 2.3, fast_float, simdutf,
Highway, dragonbox and llvm-libc. Their license texts are in `<platform>/licenses/` and are
installed with FlipX under `licenses/pdfium/`. The packaging scripts in bblanchon/pdfium-binaries
are MIT-licensed (`<platform>/LICENSE`).
