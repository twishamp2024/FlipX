# Contributing to FlipX

Thanks for your interest in FlipX. This guide explains how to set up a build, what the code
expects, and how to get a change merged.

## Ways to help

- **Report a bug** with the [bug report form](https://github.com/twishamp2024/FlipX/issues/new?template=bug_report.yml).
  Include your OS, GPU backend and FlipX version (all three are printed at the top of
  `flipx.log`).
- **Suggest a feature** with the [feature request form](https://github.com/twishamp2024/FlipX/issues/new?template=feature_request.yml).
- **Test on macOS or Linux.** Those builds are produced by CI but have not been run by the
  author yet; reports from real machines are especially useful.
- **Send a pull request.** For anything larger than a small fix, open an issue first so the
  approach can be agreed before you spend time on it.

Security problems must not be reported in public issues. See [SECURITY.md](SECURITY.md).

## Building

The full instructions, including toolchain versions, are in the
[README](README.md#building). In short:

```sh
cmake --preset windows-mingw-release   # or macos-release / linux-release
cmake --build --preset windows-mingw-release
ctest --preset windows-mingw-release
```

PDFium is downloaded and SHA-256-verified at configure time. Machine-specific settings (for
example a `PATH` entry for MSYS2) belong in a `CMakeUserPresets.json`, which is git-ignored.

Debug presets (`windows-mingw-debug`, `macos-debug`, `linux-debug`) are also available.

## Project layout

| Path | Contents |
|---|---|
| `app/` | Application entry point, service wiring, `--capture` tour |
| `src/<module>/` | Static libraries: `core`, `pdf`, `storage`, `animation`, `reader`, `library`, `platform`, `audio` |
| `qml/` | QML module `FlipX`: screens, components, theme |
| `shaders/` | Page-curl and shadow shaders (compiled with Qt ShaderTools) |
| `tests/<module>/` | GoogleTest suites, one directory per module |
| `docs/modules/` | One design note per module |
| `cmake/` | Compiler settings, PDFium fetch, packaging |
| `packaging/` | Platform installers and metadata |
| `tools/` | Developer tools: icon generator, sample book generator |
| `third_party/pdfium/` | PDFium pin file (binaries are downloaded, never committed) |

Read the design note in [docs/modules/](docs/modules/) for the module you are changing before
you change it, and update it if your change alters the design.

## Code style

- **C++20**, Qt 6 idioms. 4-space indentation, no tabs, LF line endings
  (see [.editorconfig](.editorconfig)).
- Everything lives in the `flipx` namespace. Classes are `PascalCase`, functions and variables
  `camelCase`, members prefixed `m_`.
- Errors cross module boundaries as `Result<T>` (see `src/core/Result.h`), not exceptions.
- Every PDFium call goes through the PDFium library lock; never call PDFium directly from new
  code outside `src/pdf/pdfium/`.
- PDFs are untrusted input. Keep render sizes capped, never enable JavaScript, XFA or
  form-fill, and keep external-link confirmation in place.
- Third-party code never goes into `src/`.
- QML components use the `Theme` singleton for colours, sizes and fonts instead of literals.

Compiler warnings are enabled project-wide (`cmake/FlipXCompilerSettings.cmake`); new code
should build without warnings.

## Tests

- Add or update tests in `tests/<module>/` for every behaviour change.
- Test PDFs are generated in code with `tests/common/PdfFixtureBuilder`. **Do not commit
  binary fixtures.**
- Tests must pass headless: run them with `QT_QPA_PLATFORM=offscreen`, as CI does.
- Timing benchmarks are registered as `DISABLED_` tests so they never gate a build.

For UI changes, run the capture tour and look at the screenshots:

```sh
FlipX --data-dir /tmp/flipx-test --capture /tmp/flipx-shots sample.pdf
```

`flipx_samplebook` writes a suitable `sample.pdf`.

## Commits and pull requests

- Keep each pull request focused on one change.
- Write commit subjects in the imperative mood ("Fix spread layout for odd page counts"), at
  most about 72 characters, with a body that explains *why* when it is not obvious.
- Make sure `ctest` passes locally and fill in the pull request template.
- Add a line under **Unreleased** in [CHANGELOG.md](CHANGELOG.md) for user-visible changes.
- CI builds and tests on Windows, macOS and Linux; a pull request is merged once CI is green
  and it has been reviewed.

By contributing, you agree that your contributions are licensed under the
[MIT License](LICENSE).

## Code of Conduct

Everyone taking part in this project is expected to follow the
[Code of Conduct](CODE_OF_CONDUCT.md).
