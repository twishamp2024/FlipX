#pragma once

#include "DatabaseManager.h"

#include "core/ISettingsStore.h"

#include <QDateTime>
#include <QList>
#include <QString>

#include <optional>

namespace flipx {

// All repositories use prepared statements with bound values only, never
// string-concatenated SQL. They hold a non-owning pointer to the manager
// and report failures by returning false / std::nullopt / -1 and logging to
// lcStorage.

// ------------------------------------------------------------------ documents
struct DocumentRecord {
    qint64 id = -1;
    QString filePath;      // absolute, cleaned path
    QString title;
    QString author;
    int pageCount = 0;
    qint64 fileSize = 0;
    QDateTime dateAdded;   // UTC
    QDateTime lastOpened;  // UTC, invalid if never opened
    QString coverPath;     // absolute path of cover PNG, may be empty
    QString fingerprint;   // see LibraryManager::fingerprintFile
};

enum class LibrarySort { Recent, Title, Author, Added };

class LibraryRepository {
public:
    explicit LibraryRepository(DatabaseManager* db) : m_db(db) {}

    // Inserts or (when file_path exists) updates; returns the row id or -1.
    qint64 upsert(const DocumentRecord& record);
    std::optional<DocumentRecord> findById(qint64 id) const;
    std::optional<DocumentRecord> findByPath(const QString& filePath) const;
    std::optional<DocumentRecord> findByFingerprint(const QString& fingerprint) const;
    // `filter` matches title, author or file name (case-insensitive substring).
    QList<DocumentRecord> list(LibrarySort sort = LibrarySort::Recent, const QString& filter = {}) const;
    int count() const;
    bool remove(qint64 id); // cascades to progress/bookmarks/history
    bool updateLastOpened(qint64 id, const QDateTime& when);
    bool updatePath(qint64 id, const QString& newPath);
    bool updateCover(qint64 id, const QString& coverPath);
    bool updateMetadata(qint64 id, const QString& title, const QString& author, int pageCount);

private:
    DatabaseManager* m_db;
};

// ------------------------------------------------------- progress & history
struct ReadingProgress {
    qint64 documentId = -1;
    int currentPage = 0;
    qreal zoomLevel = 1.0;          // custom zoom factor
    QString readingLayout;          // "single" | "double" | "continuous"
    QString zoomMode;               // "fitPage" | "fitWidth" | "custom"   (v2 column zoom_mode)
    QString coverMode;              // "auto" | "coverAlone" | "noCover"   (v2 column cover_mode)
    int rotation = 0;               // quarter turns                        (v2 column rotation)
    QDateTime lastUpdated;
};

struct HistoryEntry {
    qint64 documentId = -1;
    QDateTime openedAt;
};

class ReadingHistoryRepository {
public:
    explicit ReadingHistoryRepository(DatabaseManager* db) : m_db(db) {}

    bool saveProgress(const ReadingProgress& progress); // upsert
    std::optional<ReadingProgress> progress(qint64 documentId) const;
    bool recordOpened(qint64 documentId, const QDateTime& when); // also bumps documents.last_opened
    // Most recent distinct documents, newest first.
    QList<HistoryEntry> recentDocuments(int limit) const;
    QList<HistoryEntry> history(qint64 documentId) const;
    bool clearHistory();

private:
    DatabaseManager* m_db;
};

// ----------------------------------------------------------------- bookmarks
struct Bookmark {
    qint64 id = -1;
    qint64 documentId = -1;
    int pageNumber = 0; // 0-based page index
    QString title;
    QDateTime createdAt;
};

class BookmarkRepository {
public:
    explicit BookmarkRepository(DatabaseManager* db) : m_db(db) {}

    qint64 add(qint64 documentId, int pageNumber, const QString& title); // -1 on failure
    bool remove(qint64 bookmarkId);
    bool rename(qint64 bookmarkId, const QString& title);
    QList<Bookmark> forDocument(qint64 documentId) const; // ordered by page, then created_at
    std::optional<Bookmark> find(qint64 documentId, int pageNumber) const;

private:
    DatabaseManager* m_db;
};

// ------------------------------------------------------------------ settings
class SettingsRepository final : public ISettingsStore {
public:
    explicit SettingsRepository(DatabaseManager* db) : m_db(db) {}

    QVariantMap loadAll() override;
    bool save(const QString& key, const QVariant& value) override; // stored as text (QVariant -> JSON scalar)
    bool remove(const QString& key) override;
    std::optional<QVariant> value(const QString& key) const;

private:
    DatabaseManager* m_db;
};

} // namespace flipx
