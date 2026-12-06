#include "LibraryManager.h"

#include "core/Logger.h"

#include <QSet>

namespace flipx {

namespace {
constexpr int kMinLimit = 1;
constexpr int kMaxLimit = 100;
} // namespace

RecentBooksManager::RecentBooksManager(LibraryRepository* library, ReadingHistoryRepository* history,
                                       QObject* parent)
    : QAbstractListModel(parent), m_library(library), m_history(history)
{
    refresh();
}

void RecentBooksManager::setLimit(int limit)
{
    const int clamped = qBound(kMinLimit, limit, kMaxLimit);
    if (clamped == m_limit)
        return;
    m_limit = clamped;
    refresh(); // emits countChanged (the limit's NOTIFY signal)
}

void RecentBooksManager::refresh()
{
    QList<Row> rows;
    if (m_library && m_history) {
        // Ask for more than needed: some of the most recent books may have
        // been deleted or moved on disk and are skipped.
        const QList<HistoryEntry> entries = m_history->recentDocuments(m_limit * 2);
        QSet<qint64> seen;
        for (const HistoryEntry& entry : entries) {
            if (rows.size() >= m_limit)
                break;
            if (seen.contains(entry.documentId))
                continue;
            seen.insert(entry.documentId);
            const std::optional<DocumentRecord> record = m_library->findById(entry.documentId);
            if (!record)
                continue;
            Row row = detail::makeLibraryEntry(*record, m_history);
            if (!row.fileExists)
                continue;
            rows.append(std::move(row));
        }
    }

    beginResetModel();
    m_rows = std::move(rows);
    endResetModel();
    emit countChanged();
}

bool RecentBooksManager::clearHistory()
{
    if (!m_history)
        return false;
    const bool ok = m_history->clearHistory();
    if (!ok)
        qCWarning(lcLibrary) << "Clearing the reading history failed";
    refresh();
    return ok;
}

int RecentBooksManager::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant RecentBooksManager::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    return detail::libraryRoleData(m_rows.at(index.row()), role);
}

QHash<int, QByteArray> RecentBooksManager::roleNames() const
{
    return detail::libraryRoleNames();
}

} // namespace flipx
