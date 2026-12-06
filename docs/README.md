# FlipX documentation

Design notes, one per module. Start with [app](modules/app.md) for how the pieces are wired
together, then read the note for the module you are working on.

| Module | Note | Covers |
|---|---|---|
| `app` | [app.md](modules/app.md) | Startup, service wiring, QML exposure, capture tour |
| `pdf` | [pdf.md](modules/pdf.md) | PDFium integration, locking, renderer pool, search, outline, text |
| `storage` | [storage.md](modules/storage.md) | SQLite schema, migrations, repositories |
| `animation` | [animation.md](modules/animation.md) | Page-curl geometry, shaders, state machine, gestures, texture cache |
| `reader` | [reader.md](modules/reader.md) | Layouts, navigation, zoom, page manager, image provider |
| `library` | [library.md](modules/library.md) | Import, de-duplication, recent books, metadata |
| `platform`, `audio` | [audio-platform.md](modules/audio-platform.md) | OS integration, URL safety, page-turn sound |

Other documents:

- [Building, running and packaging](../README.md#building)
- [Contributing](../CONTRIBUTING.md)
- [PDFium pin and how it is fetched](../third_party/pdfium/README.md)
- [Third-party licences](../THIRD_PARTY_LICENSES.md)

Screenshots used in the README live in [images/](images/); they are produced by the app's
`--capture` tour.
