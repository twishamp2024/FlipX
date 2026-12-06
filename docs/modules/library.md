# Library module (`src/library`, target `flipx_library`)

The library module turns PDF files on disk into library entries (SQLite rows
in `documents`, see `docs/modules/storage.md`), keeps them presentable to QML
and recognises books after they were moved or renamed.

| Class / function | QML singleton | Purpose |
|---|---|---|
| `BookMetadata` | - | Display title/author from PDF metadata or the file name |
| `fingerprintFile()` | - | Content fingerprint for move/rename detection |
| `ImportController` | `Importer` | Background import queue (files, drops, folders) |
| `LibraryManager` | `Library` | Searchable, sortable list model of all books |
| `RecentBooksManager` | `Recent` | "Continue reading" model |
| `detail::LibraryEntry` & helpers (`LibraryRoles.h`) | - | Shared row type, roles and formatting for both models |

## Titles (`BookMetadata`)

`fromPdf(meta, path)`:

1. The PDF `/Title` is sanitised: BOM / U+FFFD removed, control characters
   turned into spaces, whitespace collapsed, capped at 512 characters.
2. Office export prefixes are stripped (`Microsoft Word - `,
   `Microsoft Office PowerPoint: ` ...), then one trailing document extension
   (`.docx`, `.pptx`, `.pdf`, ...) unless the title looks like a path.
3. The title is **rejected** (file-name title used instead) when it is empty,
   has no letter/digit, is a known placeholder (`untitled`, `document`,
   `unknown`, `title`, `no title`, ...), is a numbered placeholder
   (`Document1`, `Untitled-3`, `Presentation 2`), looks like a path
   (`C:\...`, `/home/...`, `\\server`, `file:`), or equals the file name after
   normalising separators and case (`my_great-book` for `my_great-book.pdf`).
4. Authors are sanitised the same way; placeholders (`Administrator`, `user`,
   `owner`, `unknown`, ...) become empty.

`titleFromFileName(path)`: base name (a second document extension such as
`report.doc.pdf` is dropped), split on runs of whitespace `_ - .`, then each
token split at camel-case boundaries (`myGreatBook` -> my Great Book,
`HTMLParser` -> HTML Parser; a single leading lower-case letter stays attached,
so `iPhone`/`eBook` survive). Words are title-cased except minor words
(`of`, `the`, `and`, ...) in the middle; words containing upper-case letters
(acronyms like `NASA`, deliberate mixed case like `iPhone`) are kept as
written. A "shouting" file name (two or more all-caps words, e.g.
`THE_ART_OF_WAR`) is lower-cased first so it becomes `The Art of War`, while a
single all-caps word (`NASA.pdf`) is kept as an acronym.

## Fingerprint

`SHA-1( file size as 8 little-endian bytes || first 64 KiB || last 64 KiB )`,
lower-case hex (40 chars). For files smaller than 64 KiB the head and tail
are both the whole file. Reading at most 128 KiB keeps it O(1) for huge books
while size + both ends make accidental collisions practically impossible for
real PDFs (the trailer/xref live at the end, the header and first objects at
the start). Empty string when the file cannot be read.

## Import pipeline (`ImportController`)

```
importUrls / importPaths (GUI)            worker (QtConcurrent::run)          GUI thread
 - non-local URLs -> importFailed   ->  prepare(path, coversDir):          ->  onPrepared():
 - folders: non-recursive *.pdf          validate (exists, file, readable,      store(): dedup + upsert
   (case-insensitive), sorted            non-empty, %PDF- header)               imported / importFailed
 - de-duplicated against queue           fingerprint                            next file / finished
 - queue (one file at a time)            PdfDocumentFactory::open
                                         BookMetadata::fromPdf
                                         cover: renderPage(0) -> PNG
```

* **Threading.** Exactly one worker job runs at a time
  (`QFutureWatcher<Prepared>`). `prepare()` is a static function that touches
  only its arguments, PDFium (serialised by the PDF module's global lock) and
  the covers directory; every database access happens on the GUI thread
  (the SQLite connection is bound to it). The destructor clears the queue and
  waits for the running job.
* **Encrypted PDFs** (`PasswordRequired`, `IncorrectPassword`,
  `UnsupportedSecurity`) are imported without being opened: title from the
  file name, page count 0, no cover. The reader fills in the rest after the
  user enters the password.
* **Rejected files** produce `importFailed(path, reason)` with a user-facing
  reason ("This file is not a PDF document.", "The file is empty.", ...) and
  update `lastError`. Unopenable or page-less PDFs are rejected too.
* **Cover.** Page 0 is rendered directly with `IPdfDocument::renderPage` at
  the largest size fitting 360x480 with the page's aspect ratio (US Letter ->
  360x466), on white, saved via `QSaveFile` as `<fingerprint>.png` (RGB32, no
  alpha) in `AppPaths::coversDir()`. A failed cover does not fail the import.
* **Deduplication** (in `store()`):
  1. same path -> update that row (keeps `date_added`, `last_opened`; for an
     encrypted re-import the known title/pages/cover are kept);
  2. else same fingerprint and the old file **no longer exists** -> the file
     was moved/renamed: `updatePath` on the existing row (history, progress and
     bookmarks stay attached), then upsert the fresh metadata;
  3. else same fingerprint and the old file still exists -> an identical copy:
     no new row, `imported` reports the existing id;
  4. else insert.
  A cover replaced by a new one (content changed) is deleted from the covers
  directory.
* `busy` is true from the first queued file until the queue drains;
  `pending` = files still queued, `completed` = files processed (success or
  failure) in the current batch; `finished(imported, failed)` ends a batch.
* `libraryIdForPath()` returns the id of a known file, otherwise queues an
  import (next event-loop turn) and returns -1.
* `waitForIdle(ms)` spins a local event loop until idle (tests only).

## Models

`LibraryManager` rows come from `LibraryRepository::list(sort, searchText)`
plus `ReadingHistoryRepository::progress()` for `currentPage`. File and cover
existence are checked with `QFileInfo` when rows are (re)built, so `data()`
never touches the disk. `coverUrl` is a `file:` URL string only when the cover
file exists, `""` otherwise.

* `progress` = `(currentPage + 1) / pageCount`, 0 when never opened or the
  page count is unknown.
* `fileSizeText`: `"0 KB"`, `"500 bytes"`, `"842 KB"` (KiB, rounded),
  `"2.4 MB"`, `"1.2 GB"` (one decimal).
* `lastOpenedText`: `"Never"` (invalid), `"Just now"` (< 1 minute),
  `"Today"`, `"Yesterday"`, `"N days ago"` (2-6), else the locale's short date.
* **Change notifications.** `refresh()` diffs the new row list against the
  old one by id: if the surviving rows keep their relative order it emits
  `rowsRemoved` / `rowsInserted` for contiguous runs and `dataChanged` for
  changed rows (so delegates are not recreated when one book is added or its
  progress changes); a reordering (sort change, a book jumping to the top of
  "recent") falls back to a model reset. `refreshEntry(id)` updates a single
  row with `dataChanged`, removes it if the row vanished, or re-queries when
  the id is new (insert). Setting `searchText` / `sortMode` re-queries;
  unknown sort modes are ignored with a warning.
* **remove(id)** deletes the database row (cascading to progress, bookmarks,
  history) and the cover PNG - but only through
  `detail::deleteCoverFile()`, which refuses anything that is not a regular,
  non-symlink `.png` located directly in `AppPaths::coversDir()` (compared by
  canonical path). The database therefore cannot make FlipX delete arbitrary
  files, and the PDF itself is never touched.
* **locate(id, url)** validates the new file (local, exists, regular,
  readable, `%PDF-` header, not already another entry), then `updatePath`,
  refreshes size and fingerprint, and re-queries. It returns a user-facing
  error message or `""`.

`RecentBooksManager` asks `recentDocuments(limit * 2)` (some recent books may
be gone), resolves each id, skips rows whose file no longer exists and keeps
at most `limit` (1..100, default 8). It always resets (small list).

## Tests

* `tests/library/tst_bookmetadata.cpp` (gtest): title derivation, junk
  rejection, sanitisation, fingerprint algorithm (compared with an
  independent reference implementation), stability and change detection.
* `tests/library/tst_library.cpp` (Qt Test): import of a generated sample
  book (metadata, cover size and location, row), duplicate/copy/moved file
  handling, encrypted and invalid files, folder import, model search/sort,
  roles, `refreshEntry`/insert notifications (`QAbstractItemModelTester`),
  remove (PDF kept, cover deleted, foreign files never deleted), missing file
  + `locate()`, formatting, recent-books ordering and filtering.
