# Storage module (settings + persistence)

Owned sources: `src/core/AppSettings.{h,cpp}`, `src/storage/**`, `tests/storage/**`.
Targets: `flipx_core` (AppSettings), `flipx_storage`, `storage_tests` (GoogleTest),
`tst_appsettings` (Qt Test).

## What it does

* **`AppSettings`** (core) – the application preferences object exposed to QML as
  the `Settings` singleton. Every property validates/clamps its input, persists
  through an `ISettingsStore` immediately and emits its NOTIFY signal only on a
  real change. Also owns keyboard shortcut overrides.
* **`DatabaseManager`** – owns one SQLite connection (`QSQLITE`) and the
  versioned schema (`PRAGMA user_version`), runs migrations, offers a nestable
  `transaction()` helper.
* **Repositories** (`Repositories.h`) – `LibraryRepository`,
  `ReadingHistoryRepository`, `BookmarkRepository`, `SettingsRepository`
  (the SQLite `ISettingsStore`). All SQL uses prepared statements with bound
  values; nothing user-supplied is ever concatenated into SQL.

## Threading

Everything runs on the GUI thread. A `QSqlDatabase` connection is bound to the
thread that opened it; `DatabaseManager` must be used from that thread only.
Repositories are cheap, non-owning views over the manager and hold no state.

## DatabaseManager

* **Connection naming** – every instance gets a unique connection name
  (`flipx-db-<n>`, atomic counter), so several managers (tests, tools) can
  coexist.
* **open(path, targetVersion)** – validates arguments (`InvalidArgument`),
  checks that the parent directory exists and that the path is not a directory
  (`IoError`), opens the connection with `QSQLITE_BUSY_TIMEOUT`, applies the
  PRAGMAs and migrates. `":memory:"` is supported (no WAL for in-memory DBs).
  Any failure closes the connection again and returns `DatabaseError` with a
  human readable message that is also available from `lastError()`.
* **PRAGMAs** – `foreign_keys=ON` (verified; a warning is logged if the SQLite
  build cannot enforce them), `journal_mode=WAL` for files, `synchronous=NORMAL`,
  `busy_timeout=5000`.
* **Downgrade protection** – a database whose `user_version` is newer than
  `kSchemaVersion` is refused with an explanation (written by a newer FlipX,
  downgrade unsupported). Opening a v2 database with `targetVersion = 1` does
  not downgrade it; migrations only go forward.
* **Migrations** – one transaction per step: the step's DDL plus
  `PRAGMA user_version = N` commit together, so a failed step rolls back and
  leaves the database at the last good version with a clear `lastError()`.
  * v1: `documents`, `reading_progress`, `bookmarks`, `settings`,
    `reading_history`; `FOREIGN KEY ... ON DELETE CASCADE` from progress,
    bookmarks and history to documents; CHECK constraints on non-negative
    counts/pages, positive zoom, non-empty path/key; indexes
    `documents(last_opened)`, `documents(title)`,
    `bookmarks(document_id, page_number)`,
    `reading_history(document_id, opened_at)`, `reading_history(opened_at)`.
  * v2: `documents.fingerprint TEXT NOT NULL DEFAULT ''` + index,
    `reading_progress.zoom_mode DEFAULT 'fitPage'`,
    `cover_mode DEFAULT 'auto'`, `rotation INTEGER DEFAULT 0 CHECK 0..3`.
    `ALTER TABLE ... ADD COLUMN ... DEFAULT` gives existing rows the defaults.
* **transaction(work)** – commits when `work` returns true, rolls back
  otherwise (also on exceptions, which are rethrown). Nested calls join the
  outer transaction; a failing inner call marks the whole transaction
  rollback-only.
* **close()** – closes and removes the connection; all `QSqlDatabase` /
  `QSqlQuery` handles are scoped so no "connection still in use" warning is
  produced. The destructor calls `close()`.

## Repositories

* **Dates** – ISO-8601 UTC with milliseconds (`Qt::ISODateWithMs`), so string
  order equals chronological order and `MAX()`/`ORDER BY` work on the text.
  Invalid `QDateTime` is stored as SQL NULL (`last_opened`).
* **LibraryRepository**
  * `upsert` uses `INSERT ... ON CONFLICT(file_path) DO UPDATE` inside a
    transaction and returns the (stable) row id; an existing cover path,
    fingerprint and `last_opened` are kept when the new record leaves them
    empty/invalid. Paths are trimmed and `QDir::cleanPath`ed.
  * Sorting: Recent = `last_opened DESC NULLS LAST, date_added DESC`;
    Title/Author case-insensitive ascending (SQL `NOCASE`, then a Unicode-aware
    `QString::compare(CaseInsensitive)` stable sort; empty titles sort by file
    name, unknown authors last); Added = `date_added DESC`.
  * Filter: case-insensitive substring over title, author or *file name*.
    For ASCII needles SQL pre-filters with `LIKE ? ESCAPE '\'` (the needle's
    `\`, `%`, `_` are escaped so they match literally); the final decision is
    always made in C++ (`QString::contains(CaseInsensitive)` on title, author
    and `QFileInfo::fileName()`), which also handles non-ASCII case folding
    that SQLite's `LIKE` does not.
  * Missing files: the repository never checks the file system; a record whose
    file vanished is still listed/returned and can be relinked with
    `updatePath` (the library module decides how to present it).
  * `findByFingerprint` prefers the most recently opened copy.
* **ReadingHistoryRepository**
  * `saveProgress` is an upsert on `document_id`; rotation is normalised to
    0..3 quarter turns; negative pages / non-positive or non-finite zoom are
    rejected.
  * `recordOpened` updates `documents.last_opened` and inserts the history row
    in one transaction (unknown document id -> rollback, false).
  * `recentDocuments` = `GROUP BY document_id ORDER BY MAX(opened_at) DESC`.
  * `clearHistory` deletes all history rows *and* resets
    `documents.last_opened` so no trace of reading activity remains.
* **BookmarkRepository** – ordered by page, then `created_at`, then id.
* **SettingsRepository** – values are stored as JSON scalar text: `true`/
  `false`, integers, doubles (always containing `.`/`e`, so `1.0` reloads as a
  double, `1` as an int), JSON strings. `QColor` is stored as the JSON string
  `"#AARRGGBB"`. `loadAll()` returns properly typed `QVariant`s
  (bool / int / qlonglong / double / QString); colours come back as strings and
  are converted by `AppSettings`. Non-JSON legacy text is returned as a raw
  string. Lists/maps are rejected.

## AppSettings

* **Defaults** are the in-class member initialisers; `defaultValues()` reads
  them through the meta-object from a pristine instance, so there is a single
  source of truth.
* **Setters** – choices are matched case-insensitively after trimming and
  normalised to the canonical spelling (invalid values are ignored with a
  warning); ints are clamped; reals are clamped, non-finite values ignored and
  compared with an epsilon; colours must be valid and are normalised to 8-bit
  ARGB so the in-memory value equals what is persisted (`"#AARRGGBB"`).
* **load()** reads every key, converts strictly to the property type (bools
  from bool/0/1/"true"/"false", numbers from numbers or numeric strings,
  colours from `QColor` or colour strings), drops invalid values (logged) and
  applies values through the setters with persistence suppressed; keys missing
  from the store get their default. Signals fire only for real changes.
* **resetToDefaults()** restores every property (not shortcuts), emitting each
  changed signal, and *removes* the keys from the store rather than writing the
  defaults, so a future release can change a default without stale values
  shadowing it. Reloading afterwards yields the defaults.
* **Shortcuts** – defaults: open=Ctrl+O, search=Ctrl+F, bookmark=Ctrl+B,
  zoomIn=Ctrl++, zoomOut=Ctrl+-, previousPage=Left, nextPage=Right,
  firstPage=Home, lastPage=End, fullscreen=F11, escape=Esc, toggleLayout=Ctrl+L,
  thumbnails=Ctrl+T, contents=Ctrl+Shift+O. `setShortcut` parses with
  `QKeySequence::PortableText`, rejects empty/unknown keys, bare modifiers and
  partial parses, stores the canonical portable text under
  `shortcut.<action>` only when it differs from the default (setting the
  default removes the override) and emits `shortcutsChanged` on real change.
  `resetShortcuts` removes every `shortcut.*` key, including stale ones.
* Works with a null store (no persistence) for headless tests.

## Tests

* `storage_tests` (GoogleTest, 23 cases): fresh schema (tables, columns,
  indexes), WAL + reopen, unique connections / clean close, nested
  transaction rollback, v1 -> v2 migration with data preservation and
  defaults, failed migration rollback, newer-version refusal, no downgrade,
  error handling (non-existent dir, file as directory, directory as DB,
  non-SQLite file, closed DB), library upsert / find* / sort / filter with
  `%` and `_` / remove cascade / missing-file relink / cover + metadata,
  bookmarks, progress upsert incl. v2 columns, typed settings, history
  (recordOpened, distinct recent ordering, last_opened bump, clearHistory),
  date round-trip.
* `tst_appsettings` (Qt Test, 19 functions): defaults, every numeric clamp,
  every choice set, colours, NOTIFY exactly once per real change, persistence
  round-trips through `InMemorySettingsStore` and `SettingsRepository`,
  invalid/loose stored values, resetToDefaults, shortcuts.
