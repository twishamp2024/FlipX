# Changelog

All notable changes to FlipX are recorded here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added
- Repository documentation: contributing guide, security policy, code of conduct, issue and
  pull request templates, screenshots in the README.
- CI publishes a GitHub release with the Windows, macOS and Linux packages when a `v*` tag
  is pushed.

### Fixed
- `packaging/linux/build-appimage.sh` is now executable, so the Linux CI packaging step can
  run it.

## [1.0.0] - 2026-12-06

First public version.

### Added
- PDF reading with single-page, two-page spread (with cover handling) and continuous layouts.
- GPU page-curl animation using Qt RHI shaders (Direct3D, Metal, Vulkan, OpenGL), with
  drag-to-turn, flings and queued turns.
- Library with covers, progress, "Continue reading", search, sort, and folder import.
- Table of contents, thumbnails, bookmarks, full-text search, text selection, internal links
  and confirmed external links.
- Light, sepia, dark and system themes; remappable shortcuts; optional page-turn sound.
- PDFium pinned to `chromium/8193`, built without V8 and XFA, downloaded and verified at
  configure time.
- Packaging for Windows (ZIP, Inno Setup), macOS (DMG) and Linux (TGZ, AppImage).

[Unreleased]: https://github.com/twishamp2024/FlipX/compare/v1.0.0...HEAD
[1.0.0]: https://github.com/twishamp2024/FlipX/releases/tag/v1.0.0
