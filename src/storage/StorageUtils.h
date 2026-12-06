#pragma once

// Private helpers shared by the storage repositories. Not part of the public
// storage API.

#include "DatabaseManager.h"

#include "core/Logger.h"

#include <QDateTime>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QVariant>

#include <optional>

namespace flipx::storage_detail {

// ISO-8601 UTC with milliseconds; lexicographic order == chronological order.
inline QString toDbDate(const QDateTime& when)
{
    return when.toUTC().toString(Qt::ISODateWithMs);
}

// NULL for an invalid date, otherwise the ISO string.
inline QVariant toDbDateOrNull(const QDateTime& when)
{
    if (!when.isValid())
        return QVariant(QMetaType(QMetaType::QString));
    return toDbDate(when);
}

inline QDateTime fromDbDate(const QVariant& value)
{
    if (value.isNull())
        return {};
    const QString text = value.toString();
    if (text.isEmpty())
        return {};
    QDateTime parsed = QDateTime::fromString(text, Qt::ISODateWithMs);
    if (!parsed.isValid())
        parsed = QDateTime::fromString(text, Qt::ISODate);
    if (!parsed.isValid())
        return {};
    return parsed.toUTC();
}

inline QDateTime nowUtc()
{
    return QDateTime::currentDateTimeUtc();
}

// Qt binds a null QString as SQL NULL; text columns are NOT NULL, so map
// null strings to empty strings.
inline QString text(const QString& value)
{
    return value.isNull() ? QStringLiteral("") : value;
}

// Returns an open database or std::nullopt (logging `context`).
inline std::optional<QSqlDatabase> openDatabase(const DatabaseManager* db, const char* context)
{
    if (!db || !db->isOpen()) {
        qCWarning(lcStorage) << context << "failed: database is not open";
        return std::nullopt;
    }
    return db->database();
}

// Prepares `sql` on `query`, logging failures.
inline bool prepare(QSqlQuery& query, const QString& sql, const char* context)
{
    if (query.prepare(sql))
        return true;
    qCWarning(lcStorage).noquote() << context << "- prepare failed:" << query.lastError().text();
    return false;
}

// Executes a prepared query, logging failures.
inline bool execute(QSqlQuery& query, const char* context)
{
    if (query.exec())
        return true;
    qCWarning(lcStorage).noquote() << context << "- query failed:" << query.lastError().text();
    return false;
}

} // namespace flipx::storage_detail
