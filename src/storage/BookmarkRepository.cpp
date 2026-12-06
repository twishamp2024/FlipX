#include "Repositories.h"

#include "StorageUtils.h"

namespace flipx {

using namespace storage_detail;

namespace {

const QString kBookmarkColumns = QStringLiteral("id, document_id, page_number, title, created_at");

Bookmark bookmarkFromQuery(const QSqlQuery& q)
{
    Bookmark b;
    b.id = q.value(0).toLongLong();
    b.documentId = q.value(1).toLongLong();
    b.pageNumber = q.value(2).toInt();
    b.title = q.value(3).toString();
    b.createdAt = fromDbDate(q.value(4));
    return b;
}

} // namespace

qint64 BookmarkRepository::add(qint64 documentId, int pageNumber, const QString& title)
{
    constexpr const char* context = "BookmarkRepository::add";
    if (documentId < 0 || pageNumber < 0) {
        qCWarning(lcStorage) << context << "rejected document" << documentId << "page" << pageNumber;
        return -1;
    }
    const auto database = openDatabase(m_db, context);
    if (!database)
        return -1;
    QSqlQuery q(*database);
    if (!prepare(q,
                 QStringLiteral("INSERT INTO bookmarks (document_id, page_number, title, created_at) "
                                "VALUES (?, ?, ?, ?)"),
                 context))
        return -1;
    q.addBindValue(documentId);
    q.addBindValue(pageNumber);
    q.addBindValue(text(title));
    q.addBindValue(toDbDate(nowUtc()));
    if (!execute(q, context))
        return -1;
    const QVariant id = q.lastInsertId();
    return id.isValid() ? id.toLongLong() : -1;
}

bool BookmarkRepository::remove(qint64 bookmarkId)
{
    constexpr const char* context = "BookmarkRepository::remove";
    const auto database = openDatabase(m_db, context);
    if (!database)
        return false;
    QSqlQuery q(*database);
    if (!prepare(q, QStringLiteral("DELETE FROM bookmarks WHERE id = ?"), context))
        return false;
    q.addBindValue(bookmarkId);
    return execute(q, context) && q.numRowsAffected() > 0;
}

bool BookmarkRepository::rename(qint64 bookmarkId, const QString& title)
{
    constexpr const char* context = "BookmarkRepository::rename";
    const auto database = openDatabase(m_db, context);
    if (!database)
        return false;
    QSqlQuery q(*database);
    if (!prepare(q, QStringLiteral("UPDATE bookmarks SET title = ? WHERE id = ?"), context))
        return false;
    q.addBindValue(text(title));
    q.addBindValue(bookmarkId);
    return execute(q, context) && q.numRowsAffected() > 0;
}

QList<Bookmark> BookmarkRepository::forDocument(qint64 documentId) const
{
    constexpr const char* context = "BookmarkRepository::forDocument";
    QList<Bookmark> result;
    const auto database = openDatabase(m_db, context);
    if (!database)
        return result;
    QSqlQuery q(*database);
    q.setForwardOnly(true);
    if (!prepare(q,
                 QStringLiteral("SELECT %1 FROM bookmarks WHERE document_id = ? "
                                "ORDER BY page_number ASC, created_at ASC, id ASC")
                     .arg(kBookmarkColumns),
                 context))
        return result;
    q.addBindValue(documentId);
    if (!execute(q, context))
        return result;
    while (q.next())
        result.append(bookmarkFromQuery(q));
    return result;
}

std::optional<Bookmark> BookmarkRepository::find(qint64 documentId, int pageNumber) const
{
    constexpr const char* context = "BookmarkRepository::find";
    const auto database = openDatabase(m_db, context);
    if (!database)
        return std::nullopt;
    QSqlQuery q(*database);
    if (!prepare(q,
                 QStringLiteral("SELECT %1 FROM bookmarks WHERE document_id = ? AND page_number = ? "
                                "ORDER BY created_at ASC, id ASC LIMIT 1")
                     .arg(kBookmarkColumns),
                 context))
        return std::nullopt;
    q.addBindValue(documentId);
    q.addBindValue(pageNumber);
    if (!execute(q, context) || !q.next())
        return std::nullopt;
    return bookmarkFromQuery(q);
}

} // namespace flipx
