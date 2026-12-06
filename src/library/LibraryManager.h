#pragma once

#include "library/LibraryRoles.h"
#include "storage/Repositories.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QList>
#include <QUrl>

namespace flipx {

class AppSettings;

// The user's library as a QML list model, exposed as singleton `Library`.
//
// Roles:
//   libraryId, filePath, fileName, title, author, pageCount, fileSize
//   (bytes), fileSizeText ("2.4 MB"), dateAdded, lastOpened (QDateTime,
//   invalid if never), lastOpenedText ("Today", "Yesterday", "3 days ago",
//   date), coverUrl (file:// URL or "" when missing), currentPage (0-based),
//   progress (0..1), fileExists (bool).
//
// Removing an entry deletes the database row (and its cover image) only; the
// PDF file itself is never touched. Entries whose file disappeared stay in the
// library flagged fileExists=false and can be relinked with locate().
class LibraryManager : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY countChanged)
    Q_PROPERTY(QString searchText READ searchText WRITE setSearchText NOTIFY searchTextChanged)
    // "recent" | "title" | "author" | "added"
    Q_PROPERTY(QString sortMode READ sortMode WRITE setSortMode NOTIFY sortModeChanged)

public:
    enum Roles {
        LibraryIdRole = Qt::UserRole + 1,
        FilePathRole,
        FileNameRole,
        TitleRole,
        AuthorRole,
        PageCountRole,
        FileSizeRole,
        FileSizeTextRole,
        DateAddedRole,
        LastOpenedRole,
        LastOpenedTextRole,
        CoverUrlRole,
        CurrentPageRole,
        ProgressRole,
        FileExistsRole,
    };

    LibraryManager(LibraryRepository* library, ReadingHistoryRepository* history, QObject* parent = nullptr);

    QString searchText() const { return m_searchText; }
    void setSearchText(const QString& text);
    QString sortMode() const { return m_sortMode; }
    void setSortMode(const QString& mode);
    int totalCount() const;

    Q_INVOKABLE void refresh();
    // Reloads one entry (after progress was saved, cover generated, ...).
    Q_INVOKABLE void refreshEntry(qint64 libraryId);
    Q_INVOKABLE bool remove(qint64 libraryId);
    // Points an entry at a new file (moved PDF). Fails if the new file is not
    // a readable PDF. Returns an error message or "" on success.
    Q_INVOKABLE QString locate(qint64 libraryId, const QUrl& newFile);
    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE int rowOf(qint64 libraryId) const;
    // Formats helpers also used by QML.
    Q_INVOKABLE static QString formatFileSize(qint64 bytes);
    Q_INVOKABLE static QString formatRelativeDate(const QDateTime& when);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void countChanged();
    void searchTextChanged();
    void sortModeChanged();
    void entryRemoved(qint64 libraryId);

private:
    using Row = detail::LibraryEntry;
    Row makeRow(const DocumentRecord& record) const;
    LibrarySort currentSort() const;
    // Replaces m_rows with `rows`, emitting fine-grained remove/insert/
    // dataChanged notifications when the relative order of the surviving
    // entries is unchanged, and a model reset otherwise.
    void applyRows(QList<Row> rows);

    LibraryRepository* m_library;
    ReadingHistoryRepository* m_history;
    QList<Row> m_rows;
    QString m_searchText;
    QString m_sortMode = QStringLiteral("recent");
};

// "Continue reading": the most recently opened books (default 8) that still
// exist on disk. Same roles as LibraryManager. Exposed as singleton `Recent`.
class RecentBooksManager : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int limit READ limit WRITE setLimit NOTIFY countChanged)
public:
    RecentBooksManager(LibraryRepository* library, ReadingHistoryRepository* history, QObject* parent = nullptr);

    int limit() const { return m_limit; }
    void setLimit(int limit);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool clearHistory();

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void countChanged();

private:
    using Row = detail::LibraryEntry;
    LibraryRepository* m_library;
    ReadingHistoryRepository* m_history;
    QList<Row> m_rows;
    int m_limit = 8;
};

} // namespace flipx
