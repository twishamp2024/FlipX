#include "Repositories.h"

#include "StorageUtils.h"

#include <cmath>

namespace flipx {

using namespace storage_detail;

namespace {

int normalizeRotation(int quarterTurns)
{
    return ((quarterTurns % 4) + 4) % 4;
}

QList<HistoryEntry> entriesFromQuery(QSqlQuery& q)
{
    QList<HistoryEntry> entries;
    while (q.next()) {
        HistoryEntry e;
        e.documentId = q.value(0).toLongLong();
        e.openedAt = fromDbDate(q.value(1));
        entries.append(e);
    }
    return entries;
}

} // namespace

bool ReadingHistoryRepository::saveProgress(const ReadingProgress& progress)
{
    constexpr const char* context = "ReadingHistoryRepository::saveProgress";
    if (progress.documentId < 0) {
        qCWarning(lcStorage) << context << "rejected an invalid document id";
        return false;
    }
    if (progress.currentPage < 0) {
        qCWarning(lcStorage) << context << "rejected negative page" << progress.currentPage;
        return false;
    }
    if (!std::isfinite(progress.zoomLevel) || progress.zoomLevel <= 0.0) {
        qCWarning(lcStorage) << context << "rejected invalid zoom level" << progress.zoomLevel;
        return false;
    }
    const auto database = openDatabase(m_db, context);
    if (!database)
        return false;

    QSqlQuery q(*database);
    if (!prepare(q,
                 QStringLiteral(
                     "INSERT INTO reading_progress (document_id, current_page, zoom_level, reading_layout, "
                     "  last_updated, zoom_mode, cover_mode, rotation) "
                     "VALUES (?, ?, ?, ?, ?, ?, ?, ?) "
                     "ON CONFLICT(document_id) DO UPDATE SET "
                     "  current_page = excluded.current_page, "
                     "  zoom_level = excluded.zoom_level, "
                     "  reading_layout = excluded.reading_layout, "
                     "  last_updated = excluded.last_updated, "
                     "  zoom_mode = excluded.zoom_mode, "
                     "  cover_mode = excluded.cover_mode, "
                     "  rotation = excluded.rotation"),
                 context))
        return false;
    q.addBindValue(progress.documentId);
    q.addBindValue(progress.currentPage);
    q.addBindValue(double(progress.zoomLevel));
    q.addBindValue(text(progress.readingLayout));
    q.addBindValue(toDbDate(progress.lastUpdated.isValid() ? progress.lastUpdated : nowUtc()));
    q.addBindValue(text(progress.zoomMode));
    q.addBindValue(text(progress.coverMode));
    q.addBindValue(normalizeRotation(progress.rotation));
    return execute(q, context);
}

std::optional<ReadingProgress> ReadingHistoryRepository::progress(qint64 documentId) const
{
    constexpr const char* context = "ReadingHistoryRepository::progress";
    const auto database = openDatabase(m_db, context);
    if (!database)
        return std::nullopt;
    QSqlQuery q(*database);
    if (!prepare(q,
                 QStringLiteral("SELECT document_id, current_page, zoom_level, reading_layout, last_updated, "
                                "zoom_mode, cover_mode, rotation FROM reading_progress WHERE document_id = ?"),
                 context))
        return std::nullopt;
    q.addBindValue(documentId);
    if (!execute(q, context) || !q.next())
        return std::nullopt;

    ReadingProgress p;
    p.documentId = q.value(0).toLongLong();
    p.currentPage = q.value(1).toInt();
    p.zoomLevel = q.value(2).toDouble();
    p.readingLayout = q.value(3).toString();
    p.lastUpdated = fromDbDate(q.value(4));
    p.zoomMode = q.value(5).toString();
    p.coverMode = q.value(6).toString();
    p.rotation = normalizeRotation(q.value(7).toInt());
    return p;
}

bool ReadingHistoryRepository::recordOpened(qint64 documentId, const QDateTime& when)
{
    constexpr const char* context = "ReadingHistoryRepository::recordOpened";
    if (!openDatabase(m_db, context))
        return false;
    const QString stamp = toDbDate(when.isValid() ? when : nowUtc());

    return m_db->transaction([&] {
        QSqlQuery update(m_db->database());
        if (!prepare(update, QStringLiteral("UPDATE documents SET last_opened = ? WHERE id = ?"), context))
            return false;
        update.addBindValue(stamp);
        update.addBindValue(documentId);
        if (!execute(update, context))
            return false;
        if (update.numRowsAffected() <= 0) {
            qCWarning(lcStorage) << context << "unknown document id" << documentId;
            return false;
        }

        QSqlQuery insert(m_db->database());
        if (!prepare(insert, QStringLiteral("INSERT INTO reading_history (document_id, opened_at) VALUES (?, ?)"),
                     context))
            return false;
        insert.addBindValue(documentId);
        insert.addBindValue(stamp);
        return execute(insert, context);
    });
}

QList<HistoryEntry> ReadingHistoryRepository::recentDocuments(int limit) const
{
    constexpr const char* context = "ReadingHistoryRepository::recentDocuments";
    if (limit <= 0)
        return {};
    const auto database = openDatabase(m_db, context);
    if (!database)
        return {};
    QSqlQuery q(*database);
    q.setForwardOnly(true);
    if (!prepare(q,
                 QStringLiteral("SELECT document_id, MAX(opened_at) AS latest FROM reading_history "
                                "GROUP BY document_id ORDER BY latest DESC, MAX(id) DESC LIMIT ?"),
                 context))
        return {};
    q.addBindValue(limit);
    if (!execute(q, context))
        return {};
    return entriesFromQuery(q);
}

QList<HistoryEntry> ReadingHistoryRepository::history(qint64 documentId) const
{
    constexpr const char* context = "ReadingHistoryRepository::history";
    const auto database = openDatabase(m_db, context);
    if (!database)
        return {};
    QSqlQuery q(*database);
    q.setForwardOnly(true);
    if (!prepare(q,
                 QStringLiteral("SELECT document_id, opened_at FROM reading_history WHERE document_id = ? "
                                "ORDER BY opened_at DESC, id DESC"),
                 context))
        return {};
    q.addBindValue(documentId);
    if (!execute(q, context))
        return {};
    return entriesFromQuery(q);
}

bool ReadingHistoryRepository::clearHistory()
{
    constexpr const char* context = "ReadingHistoryRepository::clearHistory";
    if (!openDatabase(m_db, context))
        return false;
    // Clearing the history also forgets when each document was last opened,
    // so no trace of reading activity remains.
    return m_db->transaction([&] {
        QSqlQuery del(m_db->database());
        if (!prepare(del, QStringLiteral("DELETE FROM reading_history"), context) || !execute(del, context))
            return false;
        QSqlQuery reset(m_db->database());
        return prepare(reset, QStringLiteral("UPDATE documents SET last_opened = NULL"), context)
               && execute(reset, context);
    });
}

} // namespace flipx
