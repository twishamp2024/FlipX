#include "Repositories.h"

#include "StorageUtils.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace flipx {

using namespace storage_detail;

namespace {

const QString kColumns = QStringLiteral(
    "id, file_path, title, author, page_count, file_size, date_added, last_opened, "
    "cover_thumbnail_path, fingerprint");

QString cleanPath(const QString& path)
{
    const QString trimmed = path.trimmed();
    return trimmed.isEmpty() ? QString() : QDir::cleanPath(trimmed);
}

DocumentRecord recordFromQuery(const QSqlQuery& q)
{
    DocumentRecord r;
    r.id = q.value(0).toLongLong();
    r.filePath = q.value(1).toString();
    r.title = q.value(2).toString();
    r.author = q.value(3).toString();
    r.pageCount = q.value(4).toInt();
    r.fileSize = q.value(5).toLongLong();
    r.dateAdded = fromDbDate(q.value(6));
    r.lastOpened = fromDbDate(q.value(7));
    r.coverPath = q.value(8).toString();
    r.fingerprint = q.value(9).toString();
    return r;
}

// Escapes LIKE wildcards so user input matches literally (ESCAPE '\').
QString escapeLike(const QString& text)
{
    QString escaped;
    escaped.reserve(text.size() + 8);
    for (const QChar c : text) {
        if (c == u'\\' || c == u'%' || c == u'_')
            escaped.append(u'\\');
        escaped.append(c);
    }
    return escaped;
}

bool isAscii(const QString& text)
{
    return std::all_of(text.cbegin(), text.cend(), [](QChar c) { return c.unicode() < 0x80; });
}

QString displayTitle(const DocumentRecord& r)
{
    return r.title.trimmed().isEmpty() ? QFileInfo(r.filePath).completeBaseName() : r.title;
}

std::optional<DocumentRecord> fetchOne(const DatabaseManager* db, const QString& where, const QVariant& value,
                                       const char* context, const QString& orderBy = {})
{
    const auto database = openDatabase(db, context);
    if (!database)
        return std::nullopt;
    QSqlQuery q(*database);
    QString sql = QStringLiteral("SELECT %1 FROM documents WHERE %2").arg(kColumns, where);
    if (!orderBy.isEmpty())
        sql += QStringLiteral(" ORDER BY ") + orderBy;
    sql += QStringLiteral(" LIMIT 1");
    if (!prepare(q, sql, context))
        return std::nullopt;
    q.addBindValue(value);
    if (!execute(q, context) || !q.next())
        return std::nullopt;
    return recordFromQuery(q);
}

// Executes an UPDATE/DELETE with positional values; true if a row changed.
bool modify(DatabaseManager* db, const QString& sql, const QVariantList& values, const char* context)
{
    const auto database = openDatabase(db, context);
    if (!database)
        return false;
    QSqlQuery q(*database);
    if (!prepare(q, sql, context))
        return false;
    for (const QVariant& v : values)
        q.addBindValue(v);
    if (!execute(q, context))
        return false;
    return q.numRowsAffected() > 0;
}

} // namespace

qint64 LibraryRepository::upsert(const DocumentRecord& record)
{
    constexpr const char* context = "LibraryRepository::upsert";
    const QString path = cleanPath(record.filePath);
    if (path.isEmpty()) {
        qCWarning(lcStorage) << context << "rejected a record without a file path";
        return -1;
    }
    if (!openDatabase(m_db, context))
        return -1;

    qint64 id = -1;
    const bool ok = m_db->transaction([&] {
        QSqlQuery q(m_db->database());
        if (!prepare(q,
                     QStringLiteral(
                         "INSERT INTO documents (file_path, title, author, page_count, file_size, date_added, "
                         "  last_opened, cover_thumbnail_path, fingerprint) "
                         "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) "
                         "ON CONFLICT(file_path) DO UPDATE SET "
                         "  title = excluded.title, "
                         "  author = excluded.author, "
                         "  page_count = excluded.page_count, "
                         "  file_size = excluded.file_size, "
                         "  last_opened = COALESCE(excluded.last_opened, documents.last_opened), "
                         "  cover_thumbnail_path = CASE WHEN excluded.cover_thumbnail_path = '' "
                         "    THEN documents.cover_thumbnail_path ELSE excluded.cover_thumbnail_path END, "
                         "  fingerprint = CASE WHEN excluded.fingerprint = '' "
                         "    THEN documents.fingerprint ELSE excluded.fingerprint END"),
                     context))
            return false;
        q.addBindValue(path);
        q.addBindValue(text(record.title));
        q.addBindValue(text(record.author));
        q.addBindValue(std::max(0, record.pageCount));
        q.addBindValue(std::max<qint64>(0, record.fileSize));
        q.addBindValue(toDbDate(record.dateAdded.isValid() ? record.dateAdded : nowUtc()));
        q.addBindValue(toDbDateOrNull(record.lastOpened));
        q.addBindValue(text(record.coverPath));
        q.addBindValue(text(record.fingerprint));
        if (!execute(q, context))
            return false;

        QSqlQuery idQuery(m_db->database());
        if (!prepare(idQuery, QStringLiteral("SELECT id FROM documents WHERE file_path = ?"), context))
            return false;
        idQuery.addBindValue(path);
        if (!execute(idQuery, context) || !idQuery.next())
            return false;
        id = idQuery.value(0).toLongLong();
        return true;
    });
    return ok ? id : -1;
}

std::optional<DocumentRecord> LibraryRepository::findById(qint64 id) const
{
    return fetchOne(m_db, QStringLiteral("id = ?"), id, "LibraryRepository::findById");
}

std::optional<DocumentRecord> LibraryRepository::findByPath(const QString& filePath) const
{
    const QString path = cleanPath(filePath);
    if (path.isEmpty())
        return std::nullopt;
    return fetchOne(m_db, QStringLiteral("file_path = ?"), path, "LibraryRepository::findByPath");
}

std::optional<DocumentRecord> LibraryRepository::findByFingerprint(const QString& fingerprint) const
{
    if (fingerprint.isEmpty())
        return std::nullopt;
    // Several copies of a file share a fingerprint: prefer the most recently
    // opened one, then the oldest record.
    return fetchOne(m_db, QStringLiteral("fingerprint = ?"), fingerprint, "LibraryRepository::findByFingerprint",
                    QStringLiteral("(last_opened IS NULL), last_opened DESC, id ASC"));
}

QList<DocumentRecord> LibraryRepository::list(LibrarySort sort, const QString& filter) const
{
    constexpr const char* context = "LibraryRepository::list";
    QList<DocumentRecord> result;
    const auto database = openDatabase(m_db, context);
    if (!database)
        return result;

    const QString needle = filter.trimmed();
    // SQLite's LIKE only folds ASCII case, so the SQL pre-filter is used for
    // ASCII needles; the exact (Unicode, file-name-only) match is done below.
    const bool sqlFilter = !needle.isEmpty() && isAscii(needle);

    QString sql = QStringLiteral("SELECT %1 FROM documents").arg(kColumns);
    if (sqlFilter) {
        sql += QStringLiteral(" WHERE title LIKE ? ESCAPE '\\' OR author LIKE ? ESCAPE '\\'"
                              " OR file_path LIKE ? ESCAPE '\\'");
    }
    switch (sort) {
    case LibrarySort::Recent:
        sql += QStringLiteral(" ORDER BY (last_opened IS NULL), last_opened DESC, date_added DESC, id DESC");
        break;
    case LibrarySort::Title:
        sql += QStringLiteral(" ORDER BY title COLLATE NOCASE ASC, id ASC");
        break;
    case LibrarySort::Author:
        sql += QStringLiteral(" ORDER BY author COLLATE NOCASE ASC, title COLLATE NOCASE ASC, id ASC");
        break;
    case LibrarySort::Added:
        sql += QStringLiteral(" ORDER BY date_added DESC, id DESC");
        break;
    }

    QSqlQuery q(*database);
    q.setForwardOnly(true);
    if (!prepare(q, sql, context))
        return result;
    if (sqlFilter) {
        const QString pattern = QLatin1Char('%') + escapeLike(needle) + QLatin1Char('%');
        q.addBindValue(pattern);
        q.addBindValue(pattern);
        q.addBindValue(pattern);
    }
    if (!execute(q, context))
        return result;

    while (q.next()) {
        DocumentRecord r = recordFromQuery(q);
        if (!needle.isEmpty()) {
            const bool match = r.title.contains(needle, Qt::CaseInsensitive)
                               || r.author.contains(needle, Qt::CaseInsensitive)
                               || QFileInfo(r.filePath).fileName().contains(needle, Qt::CaseInsensitive);
            if (!match)
                continue;
        }
        result.append(std::move(r));
    }

    // Unicode-aware case-insensitive ordering (SQLite NOCASE is ASCII only).
    if (sort == LibrarySort::Title) {
        std::stable_sort(result.begin(), result.end(), [](const DocumentRecord& a, const DocumentRecord& b) {
            return displayTitle(a).compare(displayTitle(b), Qt::CaseInsensitive) < 0;
        });
    } else if (sort == LibrarySort::Author) {
        std::stable_sort(result.begin(), result.end(), [](const DocumentRecord& a, const DocumentRecord& b) {
            const bool aEmpty = a.author.trimmed().isEmpty();
            const bool bEmpty = b.author.trimmed().isEmpty();
            if (aEmpty != bEmpty)
                return bEmpty; // unknown authors last
            const int byAuthor = a.author.compare(b.author, Qt::CaseInsensitive);
            if (byAuthor != 0)
                return byAuthor < 0;
            return displayTitle(a).compare(displayTitle(b), Qt::CaseInsensitive) < 0;
        });
    }
    return result;
}

int LibraryRepository::count() const
{
    constexpr const char* context = "LibraryRepository::count";
    const auto database = openDatabase(m_db, context);
    if (!database)
        return 0;
    QSqlQuery q(*database);
    if (!prepare(q, QStringLiteral("SELECT COUNT(*) FROM documents"), context) || !execute(q, context)
        || !q.next())
        return 0;
    return q.value(0).toInt();
}

bool LibraryRepository::remove(qint64 id)
{
    return modify(m_db, QStringLiteral("DELETE FROM documents WHERE id = ?"), {id}, "LibraryRepository::remove");
}

bool LibraryRepository::updateLastOpened(qint64 id, const QDateTime& when)
{
    return modify(m_db, QStringLiteral("UPDATE documents SET last_opened = ? WHERE id = ?"),
                  {toDbDateOrNull(when), id}, "LibraryRepository::updateLastOpened");
}

bool LibraryRepository::updatePath(qint64 id, const QString& newPath)
{
    const QString path = cleanPath(newPath);
    if (path.isEmpty()) {
        qCWarning(lcStorage) << "LibraryRepository::updatePath rejected an empty path";
        return false;
    }
    return modify(m_db, QStringLiteral("UPDATE documents SET file_path = ? WHERE id = ?"), {path, id},
                  "LibraryRepository::updatePath");
}

bool LibraryRepository::updateCover(qint64 id, const QString& coverPath)
{
    return modify(m_db, QStringLiteral("UPDATE documents SET cover_thumbnail_path = ? WHERE id = ?"),
                  {text(coverPath), id}, "LibraryRepository::updateCover");
}

bool LibraryRepository::updateMetadata(qint64 id, const QString& title, const QString& author, int pageCount)
{
    return modify(m_db, QStringLiteral("UPDATE documents SET title = ?, author = ?, page_count = ? WHERE id = ?"),
                  {text(title), text(author), std::max(0, pageCount), id}, "LibraryRepository::updateMetadata");
}

} // namespace flipx
