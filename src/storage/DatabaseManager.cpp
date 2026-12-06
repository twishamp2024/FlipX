#include "DatabaseManager.h"

#include "core/Logger.h"

#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>

#include <atomic>
#include <utility>

namespace flipx {

namespace {

const QString kDriver = QStringLiteral("QSQLITE");
const QString kMemoryPath = QStringLiteral(":memory:");
constexpr int kBusyTimeoutMs = 5000;

QString nextConnectionName()
{
    static std::atomic<quint64> counter{0};
    return QStringLiteral("flipx-db-%1").arg(counter.fetch_add(1) + 1);
}

// Schema version 1: the original layout.
const QStringList& migrationV1()
{
    static const QStringList statements{
        QStringLiteral(
            "CREATE TABLE documents ("
            " id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " file_path TEXT NOT NULL UNIQUE CHECK (length(file_path) > 0),"
            " title TEXT NOT NULL DEFAULT '',"
            " author TEXT NOT NULL DEFAULT '',"
            " page_count INTEGER NOT NULL DEFAULT 0 CHECK (page_count >= 0),"
            " file_size INTEGER NOT NULL DEFAULT 0 CHECK (file_size >= 0),"
            " date_added TEXT NOT NULL,"
            " last_opened TEXT,"
            " cover_thumbnail_path TEXT NOT NULL DEFAULT ''"
            ")"),
        QStringLiteral(
            "CREATE TABLE reading_progress ("
            " document_id INTEGER PRIMARY KEY NOT NULL"
            "   REFERENCES documents(id) ON DELETE CASCADE,"
            " current_page INTEGER NOT NULL DEFAULT 0 CHECK (current_page >= 0),"
            " zoom_level REAL NOT NULL DEFAULT 1.0 CHECK (zoom_level > 0),"
            " reading_layout TEXT NOT NULL DEFAULT '',"
            " last_updated TEXT NOT NULL"
            ")"),
        QStringLiteral(
            "CREATE TABLE bookmarks ("
            " id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " document_id INTEGER NOT NULL REFERENCES documents(id) ON DELETE CASCADE,"
            " page_number INTEGER NOT NULL CHECK (page_number >= 0),"
            " title TEXT NOT NULL DEFAULT '',"
            " created_at TEXT NOT NULL"
            ")"),
        QStringLiteral(
            "CREATE TABLE settings ("
            " key TEXT PRIMARY KEY NOT NULL CHECK (length(key) > 0),"
            " value TEXT NOT NULL"
            ")"),
        QStringLiteral(
            "CREATE TABLE reading_history ("
            " id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " document_id INTEGER NOT NULL REFERENCES documents(id) ON DELETE CASCADE,"
            " opened_at TEXT NOT NULL"
            ")"),
        QStringLiteral("CREATE INDEX idx_documents_last_opened ON documents(last_opened)"),
        QStringLiteral("CREATE INDEX idx_documents_title ON documents(title)"),
        QStringLiteral("CREATE INDEX idx_bookmarks_document_page ON bookmarks(document_id, page_number)"),
        QStringLiteral("CREATE INDEX idx_history_document_opened ON reading_history(document_id, opened_at)"),
        QStringLiteral("CREATE INDEX idx_history_opened ON reading_history(opened_at)"),
    };
    return statements;
}

// Schema version 2: content fingerprint and richer reading state.
const QStringList& migrationV2()
{
    static const QStringList statements{
        QStringLiteral("ALTER TABLE documents ADD COLUMN fingerprint TEXT NOT NULL DEFAULT ''"),
        QStringLiteral("CREATE INDEX idx_documents_fingerprint ON documents(fingerprint)"),
        QStringLiteral("ALTER TABLE reading_progress ADD COLUMN zoom_mode TEXT NOT NULL DEFAULT 'fitPage'"),
        QStringLiteral("ALTER TABLE reading_progress ADD COLUMN cover_mode TEXT NOT NULL DEFAULT 'auto'"),
        QStringLiteral("ALTER TABLE reading_progress ADD COLUMN rotation INTEGER NOT NULL DEFAULT 0"
                       " CHECK (rotation BETWEEN 0 AND 3)"),
    };
    return statements;
}

} // namespace

DatabaseManager::DatabaseManager() : m_connectionName(nextConnectionName()) {}

DatabaseManager::~DatabaseManager()
{
    close();
}

Result<void> DatabaseManager::fail(const QString& message)
{
    m_lastError = message;
    qCWarning(lcStorage).noquote() << message;
    return Error(ErrorCode::DatabaseError, message);
}

Result<void> DatabaseManager::open(const QString& path, int targetVersion)
{
    close();
    m_lastError.clear();

    if (targetVersion < 1 || targetVersion > kSchemaVersion) {
        m_lastError = QStringLiteral("Invalid target schema version %1 (supported: 1..%2)")
                          .arg(targetVersion)
                          .arg(kSchemaVersion);
        qCWarning(lcStorage).noquote() << m_lastError;
        return Error(ErrorCode::InvalidArgument, m_lastError);
    }
    if (path.isEmpty()) {
        m_lastError = QStringLiteral("Cannot open database: no path given");
        qCWarning(lcStorage).noquote() << m_lastError;
        return Error(ErrorCode::InvalidArgument, m_lastError);
    }

    const bool inMemory = (path == kMemoryPath);
    if (!inMemory) {
        const QFileInfo info(path);
        if (info.exists() && !info.isFile()) {
            m_lastError = QStringLiteral("Cannot open database \"%1\": the path is not a regular file")
                              .arg(QDir::toNativeSeparators(path));
            qCWarning(lcStorage).noquote() << m_lastError;
            return Error(ErrorCode::IoError, m_lastError);
        }
        const QFileInfo dir(info.absolutePath());
        if (!dir.exists() || !dir.isDir()) {
            m_lastError = QStringLiteral("Cannot open database \"%1\": the directory \"%2\" does not exist")
                              .arg(QDir::toNativeSeparators(path), QDir::toNativeSeparators(dir.filePath()));
            qCWarning(lcStorage).noquote() << m_lastError;
            return Error(ErrorCode::IoError, m_lastError);
        }
    }

    if (!QSqlDatabase::isDriverAvailable(kDriver))
        return fail(QStringLiteral("Cannot open database: the Qt SQLite driver (QSQLITE) is not available"));

    QString openError;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(kDriver, m_connectionName);
        db.setDatabaseName(path);
        db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=%1").arg(kBusyTimeoutMs));
        if (!db.open())
            openError = db.lastError().text();
    }
    if (!openError.isNull()) {
        close();
        return fail(QStringLiteral("Cannot open database \"%1\": %2")
                        .arg(QDir::toNativeSeparators(path), openError));
    }

    if (!applyPragmas(inMemory)) {
        const QString detail = m_lastError;
        close();
        return fail(QStringLiteral("Cannot initialise database \"%1\": %2")
                        .arg(QDir::toNativeSeparators(path), detail));
    }

    const int current = schemaVersion();
    if (current < 0) {
        close();
        return fail(QStringLiteral("Cannot read the schema version of \"%1\"; it is not a valid FlipX database")
                        .arg(QDir::toNativeSeparators(path)));
    }
    if (current > kSchemaVersion) {
        close();
        return fail(QStringLiteral("Database \"%1\" uses schema version %2, which is newer than this version "
                                   "of FlipX supports (%3). It was written by a newer FlipX release and "
                                   "downgrading is not supported; please update FlipX.")
                        .arg(QDir::toNativeSeparators(path))
                        .arg(current)
                        .arg(kSchemaVersion));
    }
    if (current < targetVersion) {
        Result<void> migrated = migrateTo(targetVersion);
        if (!migrated) {
            close();
            return migrated;
        }
    }

    qCInfo(lcStorage).noquote() << "Opened database" << QDir::toNativeSeparators(path) << "at schema version"
                                << schemaVersion();
    return Result<void>::success();
}

void DatabaseManager::close()
{
    m_transactionDepth = 0;
    m_rollbackOnly = false;
    if (!QSqlDatabase::contains(m_connectionName))
        return;
    {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
        if (db.isOpen())
            db.close();
    }
    QSqlDatabase::removeDatabase(m_connectionName);
}

bool DatabaseManager::isOpen() const
{
    return QSqlDatabase::contains(m_connectionName) && QSqlDatabase::database(m_connectionName, false).isOpen();
}

QSqlDatabase DatabaseManager::database() const
{
    return QSqlDatabase::database(m_connectionName, false);
}

int DatabaseManager::schemaVersion() const
{
    if (!isOpen())
        return -1;
    QSqlQuery query(database());
    if (!query.exec(QStringLiteral("PRAGMA user_version")) || !query.next()) {
        qCWarning(lcStorage).noquote() << "Reading PRAGMA user_version failed:" << query.lastError().text();
        return -1;
    }
    bool ok = false;
    const int version = query.value(0).toInt(&ok);
    return ok ? version : -1;
}

bool DatabaseManager::exec(const QString& sql)
{
    QSqlQuery query(database());
    if (query.exec(sql))
        return true;
    m_lastError = QStringLiteral("%1 [%2]").arg(query.lastError().text(), sql.simplified());
    qCWarning(lcStorage).noquote() << "SQL failed:" << m_lastError;
    return false;
}

bool DatabaseManager::applyPragmas(bool inMemory)
{
    if (!exec(QStringLiteral("PRAGMA foreign_keys = ON")))
        return false;
    {
        QSqlQuery check(database());
        if (!check.exec(QStringLiteral("PRAGMA foreign_keys")) || !check.next()) {
            m_lastError = check.lastError().text();
            return false;
        }
        if (check.value(0).toInt() != 1)
            qCWarning(lcStorage) << "SQLite foreign key enforcement is unavailable; cascades will not apply";
    }
    if (!inMemory) {
        QSqlQuery journal(database());
        if (!journal.exec(QStringLiteral("PRAGMA journal_mode = WAL"))) {
            m_lastError = journal.lastError().text();
            return false;
        }
        if (journal.next() && journal.value(0).toString().compare(QLatin1StringView("wal"), Qt::CaseInsensitive) != 0)
            qCWarning(lcStorage) << "WAL journal mode unavailable, using" << journal.value(0).toString();
    }
    return exec(QStringLiteral("PRAGMA synchronous = NORMAL"))
           && exec(QStringLiteral("PRAGMA busy_timeout = %1").arg(kBusyTimeoutMs));
}

bool DatabaseManager::runMigrationStep(int version)
{
    const QStringList* statements = nullptr;
    switch (version) {
    case 1:
        statements = &migrationV1();
        break;
    case 2:
        statements = &migrationV2();
        break;
    default:
        m_lastError = QStringLiteral("No migration defined for schema version %1").arg(version);
        return false;
    }
    for (const QString& sql : *statements) {
        if (!exec(sql))
            return false;
    }
    // PRAGMA arguments cannot be bound; `version` is an internal integer.
    return exec(QStringLiteral("PRAGMA user_version = %1").arg(version));
}

Result<void> DatabaseManager::migrateTo(int targetVersion)
{
    if (!isOpen())
        return fail(QStringLiteral("Cannot migrate: database is not open"));
    if (targetVersion < 1 || targetVersion > kSchemaVersion) {
        m_lastError = QStringLiteral("Invalid target schema version %1 (supported: 1..%2)")
                          .arg(targetVersion)
                          .arg(kSchemaVersion);
        qCWarning(lcStorage).noquote() << m_lastError;
        return Error(ErrorCode::InvalidArgument, m_lastError);
    }
    const int current = schemaVersion();
    if (current < 0)
        return fail(QStringLiteral("Cannot migrate: the schema version could not be read"));
    if (current > kSchemaVersion)
        return fail(QStringLiteral("Cannot migrate: schema version %1 is newer than supported version %2")
                        .arg(current)
                        .arg(kSchemaVersion));

    for (int version = current + 1; version <= targetVersion; ++version) {
        m_lastError.clear();
        const bool ok = transaction([this, version] { return runMigrationStep(version); });
        if (!ok) {
            const QString detail = m_lastError.isEmpty() ? QStringLiteral("unknown error") : m_lastError;
            return fail(QStringLiteral("Migration to schema version %1 failed and was rolled back "
                                       "(database left at version %2): %3")
                            .arg(version)
                            .arg(version - 1)
                            .arg(detail));
        }
        qCInfo(lcStorage) << "Migrated database to schema version" << version;
    }
    return Result<void>::success();
}

bool DatabaseManager::transaction(const std::function<bool()>& work)
{
    if (!isOpen()) {
        m_lastError = QStringLiteral("Cannot start a transaction: database is not open");
        qCWarning(lcStorage).noquote() << m_lastError;
        return false;
    }

    if (m_transactionDepth > 0) {
        // Nested call: join the outer transaction.
        ++m_transactionDepth;
        bool ok = false;
        try {
            ok = work();
        } catch (...) {
            --m_transactionDepth;
            m_rollbackOnly = true;
            throw;
        }
        --m_transactionDepth;
        if (!ok)
            m_rollbackOnly = true;
        return ok;
    }

    QSqlDatabase db = database();
    if (!db.transaction()) {
        m_lastError = QStringLiteral("BEGIN failed: %1").arg(db.lastError().text());
        qCWarning(lcStorage).noquote() << m_lastError;
        return false;
    }
    m_transactionDepth = 1;
    m_rollbackOnly = false;

    bool ok = false;
    try {
        ok = work();
    } catch (...) {
        m_transactionDepth = 0;
        m_rollbackOnly = false;
        db.rollback();
        throw;
    }
    m_transactionDepth = 0;
    const bool rollbackOnly = std::exchange(m_rollbackOnly, false);

    if (ok && !rollbackOnly) {
        if (db.commit())
            return true;
        m_lastError = QStringLiteral("COMMIT failed: %1").arg(db.lastError().text());
        qCWarning(lcStorage).noquote() << m_lastError;
    }
    if (!db.rollback())
        qCWarning(lcStorage).noquote() << "ROLLBACK failed:" << db.lastError().text();
    return false;
}

} // namespace flipx
