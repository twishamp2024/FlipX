#pragma once

#include "core/Result.h"

#include <QSqlDatabase>
#include <QString>

#include <functional>

namespace flipx {

// Owns the SQLite connection and the versioned schema.
//
// * The schema version is stored in `PRAGMA user_version`.
// * open() runs every pending migration inside one transaction per step; a
//   failed step rolls back and open() returns DatabaseError, leaving the
//   database at the last good version.
// * Foreign keys are enabled (ON DELETE CASCADE removes progress, bookmarks
//   and history with their document). journal_mode=WAL, synchronous=NORMAL.
// * The connection is bound to the thread that called open(); FlipX only
//   touches the database from the GUI thread.
//
// Schema version 1 (the original layout):
//   documents(id, file_path UNIQUE, title, author, page_count, file_size,
//             date_added, last_opened, cover_thumbnail_path)
//   reading_progress(document_id PK, current_page, zoom_level, reading_layout,
//             last_updated)
//   bookmarks, settings, reading_history as below.
// Version 2 adds: documents.fingerprint (+ index),
//   reading_progress.zoom_mode, reading_progress.cover_mode,
//   reading_progress.rotation (with defaults for existing rows).
//
// Schema (version 2):
//   documents(id, file_path UNIQUE, title, author, page_count, file_size,
//             date_added, last_opened, cover_thumbnail_path, fingerprint)
//   reading_progress(document_id PK, current_page, zoom_level, reading_layout,
//             last_updated, zoom_mode, cover_mode, rotation)
//   bookmarks(id, document_id, page_number, title, created_at)
//   settings(key PK, value)
//   reading_history(id, document_id, opened_at)
// Dates are stored as ISO-8601 UTC strings.
class DatabaseManager {
public:
    static constexpr int kSchemaVersion = 2;

    DatabaseManager();
    ~DatabaseManager();
    DatabaseManager(const DatabaseManager&) = delete;
    DatabaseManager& operator=(const DatabaseManager&) = delete;

    // `path` may be ":memory:" for tests. `targetVersion` < kSchemaVersion is
    // only used by migration tests.
    Result<void> open(const QString& path, int targetVersion = kSchemaVersion);
    void close();
    bool isOpen() const;

    QSqlDatabase database() const;
    QString connectionName() const { return m_connectionName; }
    int schemaVersion() const;

    // Applies migrations from the current version up to `targetVersion`.
    Result<void> migrateTo(int targetVersion);

    // Runs `work` inside a transaction; commits when it returns true,
    // rolls back otherwise. Returns false on rollback or SQL failure.
    bool transaction(const std::function<bool()>& work);

    QString lastError() const { return m_lastError; }

private:
    bool exec(const QString& sql);
    bool applyPragmas(bool inMemory);
    // Runs the statements of migration step `version` (1-based).
    bool runMigrationStep(int version);
    Result<void> fail(const QString& message);

    QString m_connectionName;
    QString m_lastError;
    // transaction() nesting: inner calls join the outer transaction; a failed
    // inner call marks the whole transaction for rollback.
    int m_transactionDepth = 0;
    bool m_rollbackOnly = false;
};

} // namespace flipx
