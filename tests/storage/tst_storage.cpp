// Tests for the SQLite storage layer: schema, migrations and repositories.
#include "storage/DatabaseManager.h"
#include "storage/Repositories.h"

#include "TestHelpers.h"

#include <gtest/gtest.h>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QTimeZone>

#include <limits>
#include <mutex>

using namespace flipx;

namespace {

QDateTime utc(int year, int month, int day, int hour = 12, int minute = 0, int second = 0)
{
    return QDateTime(QDate(year, month, day), QTime(hour, minute, second), QTimeZone::UTC);
}

DocumentRecord makeDoc(const QString& path, const QString& title = {}, const QString& author = {},
                       const QDateTime& added = {})
{
    DocumentRecord r;
    r.filePath = path;
    r.title = title;
    r.author = author;
    r.pageCount = 10;
    r.fileSize = 1234;
    r.dateAdded = added.isValid() ? added : utc(2024, 1, 1);
    return r;
}

// Fresh file path inside the test temp dir (old DB/WAL/SHM files removed).
QString freshDbPath(const QString& name)
{
    const QString path = test::tempFile(QStringLiteral("storage/%1.sqlite3").arg(name));
    for (const char* suffix : {"", "-wal", "-shm", "-journal"})
        QFile::remove(path + QLatin1StringView(suffix));
    return path;
}

QStringList columns(const DatabaseManager& db, const QString& table)
{
    QStringList result;
    QSqlQuery q(db.database());
    EXPECT_TRUE(q.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table))) << q.lastError().text().toStdString();
    while (q.next())
        result << q.value(1).toString();
    return result;
}

QSet<QString> sqliteObjects(const DatabaseManager& db, const QString& type)
{
    QSet<QString> result;
    QSqlQuery q(db.database());
    q.prepare(QStringLiteral("SELECT name FROM sqlite_master WHERE type = ? AND name NOT LIKE 'sqlite_%'"));
    q.addBindValue(type);
    EXPECT_TRUE(q.exec()) << q.lastError().text().toStdString();
    while (q.next())
        result.insert(q.value(0).toString());
    return result;
}

bool execSql(const DatabaseManager& db, const QString& sql)
{
    QSqlQuery q(db.database());
    const bool ok = q.exec(sql);
    EXPECT_TRUE(ok) << sql.toStdString() << ": " << q.lastError().text().toStdString();
    return ok;
}

int scalarInt(const DatabaseManager& db, const QString& sql)
{
    QSqlQuery q(db.database());
    if (!q.exec(sql) || !q.next()) {
        ADD_FAILURE() << sql.toStdString() << ": " << q.lastError().text().toStdString();
        return -1;
    }
    return q.value(0).toInt();
}

QString scalarText(const DatabaseManager& db, const QString& sql)
{
    QSqlQuery q(db.database());
    if (!q.exec(sql) || !q.next()) {
        ADD_FAILURE() << sql.toStdString() << ": " << q.lastError().text().toStdString();
        return {};
    }
    return q.value(0).toString();
}

QStringList titles(const QList<DocumentRecord>& docs)
{
    QStringList result;
    for (const DocumentRecord& d : docs)
        result << d.title;
    return result;
}

// Collects Qt warnings while alive (used to detect connection leaks).
class WarningCollector {
public:
    WarningCollector() { s_previous = qInstallMessageHandler(&WarningCollector::handler); }
    ~WarningCollector() { qInstallMessageHandler(s_previous); }
    WarningCollector(const WarningCollector&) = delete;
    WarningCollector& operator=(const WarningCollector&) = delete;

    static QStringList messages()
    {
        const std::lock_guard lock(s_mutex);
        return s_messages;
    }
    static void clear()
    {
        const std::lock_guard lock(s_mutex);
        s_messages.clear();
    }

private:
    static void handler(QtMsgType type, const QMessageLogContext& ctx, const QString& msg)
    {
        if (type == QtWarningMsg || type == QtCriticalMsg) {
            const std::lock_guard lock(s_mutex);
            s_messages << msg;
        }
        if (s_previous)
            s_previous(type, ctx, msg);
    }

    static inline QtMessageHandler s_previous = nullptr;
    static inline std::mutex s_mutex;
    static inline QStringList s_messages;
};

class StorageTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        const Result<void> r = db.open(QStringLiteral(":memory:"));
        ASSERT_TRUE(r.ok()) << db.lastError().toStdString();
    }

    qint64 addDoc(const QString& path, const QString& title = {}, const QString& author = {},
                  const QDateTime& added = {})
    {
        const qint64 id = library.upsert(makeDoc(path, title, author, added));
        EXPECT_GT(id, 0);
        return id;
    }

    DatabaseManager db;
    LibraryRepository library{&db};
    ReadingHistoryRepository history{&db};
    BookmarkRepository bookmarks{&db};
    SettingsRepository settings{&db};
};

} // namespace

// =================================================================== schema

TEST_F(StorageTest, FreshDatabaseIsAtCurrentSchemaWithAllTablesColumnsAndIndexes)
{
    EXPECT_TRUE(db.isOpen());
    EXPECT_EQ(db.schemaVersion(), DatabaseManager::kSchemaVersion);
    EXPECT_EQ(db.schemaVersion(), 2);

    const QSet<QString> tables = sqliteObjects(db, QStringLiteral("table"));
    for (const char* t : {"documents", "reading_progress", "bookmarks", "settings", "reading_history"})
        EXPECT_TRUE(tables.contains(QLatin1StringView(t))) << t;

    EXPECT_EQ(columns(db, QStringLiteral("documents")),
              (QStringList{"id", "file_path", "title", "author", "page_count", "file_size", "date_added",
                           "last_opened", "cover_thumbnail_path", "fingerprint"}));
    EXPECT_EQ(columns(db, QStringLiteral("reading_progress")),
              (QStringList{"document_id", "current_page", "zoom_level", "reading_layout", "last_updated",
                           "zoom_mode", "cover_mode", "rotation"}));
    EXPECT_EQ(columns(db, QStringLiteral("bookmarks")),
              (QStringList{"id", "document_id", "page_number", "title", "created_at"}));
    EXPECT_EQ(columns(db, QStringLiteral("settings")), (QStringList{"key", "value"}));
    EXPECT_EQ(columns(db, QStringLiteral("reading_history")), (QStringList{"id", "document_id", "opened_at"}));

    const QSet<QString> indexes = sqliteObjects(db, QStringLiteral("index"));
    for (const char* i : {"idx_documents_last_opened", "idx_documents_title", "idx_bookmarks_document_page",
                          "idx_history_document_opened", "idx_history_opened", "idx_documents_fingerprint"})
        EXPECT_TRUE(indexes.contains(QLatin1StringView(i))) << i;

    EXPECT_EQ(scalarInt(db, QStringLiteral("PRAGMA foreign_keys")), 1);

    // Every child table cascades on document deletion.
    for (const char* t : {"reading_progress", "bookmarks", "reading_history"}) {
        QSqlQuery q(db.database());
        ASSERT_TRUE(q.exec(QStringLiteral("PRAGMA foreign_key_list(%1)").arg(QLatin1StringView(t))));
        ASSERT_TRUE(q.next()) << t;
        EXPECT_EQ(q.value(QStringLiteral("table")).toString(), QStringLiteral("documents"));
        EXPECT_EQ(q.value(QStringLiteral("on_delete")).toString(), QStringLiteral("CASCADE")) << t;
    }
}

TEST(DatabaseManagerTest, FileDatabaseUsesWalAndReopens)
{
    const QString path = freshDbPath(QStringLiteral("wal"));
    {
        DatabaseManager db;
        ASSERT_TRUE(db.open(path).ok()) << db.lastError().toStdString();
        EXPECT_EQ(scalarText(db, QStringLiteral("PRAGMA journal_mode")).toLower(), QStringLiteral("wal"));
        EXPECT_EQ(scalarInt(db, QStringLiteral("PRAGMA synchronous")), 1); // NORMAL
        EXPECT_GT(scalarInt(db, QStringLiteral("PRAGMA busy_timeout")), 0);
        LibraryRepository lib(&db);
        EXPECT_GT(lib.upsert(makeDoc(QStringLiteral("/books/a.pdf"), QStringLiteral("A"))), 0);
        db.close();
        EXPECT_FALSE(db.isOpen());
    }
    DatabaseManager again;
    ASSERT_TRUE(again.open(path).ok());
    EXPECT_EQ(again.schemaVersion(), 2);
    EXPECT_EQ(LibraryRepository(&again).count(), 1);
}

TEST(DatabaseManagerTest, InstancesUseUniqueConnectionsAndCloseCleanly)
{
    WarningCollector collector;
    WarningCollector::clear();
    {
        DatabaseManager a;
        DatabaseManager b;
        EXPECT_NE(a.connectionName(), b.connectionName());
        ASSERT_TRUE(a.open(QStringLiteral(":memory:")).ok());
        ASSERT_TRUE(b.open(QStringLiteral(":memory:")).ok());

        LibraryRepository libA(&a);
        LibraryRepository libB(&b);
        const qint64 id = libA.upsert(makeDoc(QStringLiteral("/x.pdf"), QStringLiteral("X")));
        EXPECT_GT(id, 0);
        EXPECT_EQ(libA.count(), 1);
        EXPECT_EQ(libB.count(), 0); // separate in-memory databases
        EXPECT_TRUE(libA.findById(id).has_value());
        EXPECT_EQ(libA.list().size(), 1);

        a.close();
        EXPECT_FALSE(a.isOpen());
        EXPECT_FALSE(QSqlDatabase::contains(a.connectionName()));
        // Re-opening the same manager reuses its connection name.
        ASSERT_TRUE(a.open(QStringLiteral(":memory:")).ok());
        EXPECT_EQ(libA.count(), 0);
    } // destructors close
    for (const QString& m : WarningCollector::messages())
        EXPECT_FALSE(m.contains(QStringLiteral("still in use"))) << m.toStdString();
}

TEST(DatabaseManagerTest, NestedTransactionFailureRollsBackOuter)
{
    DatabaseManager db;
    ASSERT_TRUE(db.open(QStringLiteral(":memory:")).ok());
    LibraryRepository lib(&db);

    const bool ok = db.transaction([&] {
        EXPECT_GT(lib.upsert(makeDoc(QStringLiteral("/a.pdf"), QStringLiteral("A"))), 0); // nested tx
        const bool inner = db.transaction([] { return false; });
        EXPECT_FALSE(inner);
        return true;
    });
    EXPECT_FALSE(ok);
    EXPECT_EQ(lib.count(), 0);

    EXPECT_TRUE(db.transaction([&] { return lib.upsert(makeDoc(QStringLiteral("/b.pdf"))) > 0; }));
    EXPECT_EQ(lib.count(), 1);
}

// =============================================================== migrations

TEST(MigrationTest, V1ToV2PreservesDataAndAddsDefaults)
{
    const QString path = freshDbPath(QStringLiteral("migrate"));
    {
        DatabaseManager db;
        ASSERT_TRUE(db.open(path, 1).ok()) << db.lastError().toStdString();
        EXPECT_EQ(db.schemaVersion(), 1);
        EXPECT_FALSE(columns(db, QStringLiteral("documents")).contains(QStringLiteral("fingerprint")));
        EXPECT_FALSE(columns(db, QStringLiteral("reading_progress")).contains(QStringLiteral("zoom_mode")));

        // Rows written by a v1 build (raw SQL: v2 repositories need v2 columns).
        execSql(db, QStringLiteral(
                        "INSERT INTO documents (file_path, title, author, page_count, file_size, date_added, "
                        "last_opened, cover_thumbnail_path) VALUES ('/books/old.pdf', 'Old Book', 'Ann', 42, "
                        "999, '2023-05-01T10:00:00.000Z', '2023-06-01T08:30:00.000Z', '/covers/1.png')"));
        execSql(db, QStringLiteral("INSERT INTO reading_progress (document_id, current_page, zoom_level, "
                                   "reading_layout, last_updated) VALUES (1, 17, 1.5, 'single', "
                                   "'2023-06-01T09:00:00.000Z')"));
        execSql(db, QStringLiteral("INSERT INTO bookmarks (document_id, page_number, title, created_at) "
                                   "VALUES (1, 5, 'Chapter 2', '2023-06-01T09:10:00.000Z')"));
        execSql(db, QStringLiteral("INSERT INTO settings (key, value) VALUES ('theme', '\"dark\"')"));
        execSql(db, QStringLiteral("INSERT INTO reading_history (document_id, opened_at) VALUES "
                                   "(1, '2023-06-01T08:30:00.000Z')"));
        db.close();
    }

    DatabaseManager db;
    ASSERT_TRUE(db.open(path).ok()) << db.lastError().toStdString();
    EXPECT_EQ(db.schemaVersion(), 2);

    LibraryRepository lib(&db);
    const auto doc = lib.findById(1);
    ASSERT_TRUE(doc.has_value());
    EXPECT_EQ(doc->filePath, QStringLiteral("/books/old.pdf"));
    EXPECT_EQ(doc->title, QStringLiteral("Old Book"));
    EXPECT_EQ(doc->author, QStringLiteral("Ann"));
    EXPECT_EQ(doc->pageCount, 42);
    EXPECT_EQ(doc->fileSize, 999);
    EXPECT_EQ(doc->dateAdded, utc(2023, 5, 1, 10));
    EXPECT_EQ(doc->lastOpened, utc(2023, 6, 1, 8, 30));
    EXPECT_EQ(doc->coverPath, QStringLiteral("/covers/1.png"));
    EXPECT_EQ(doc->fingerprint, QString());

    ReadingHistoryRepository hist(&db);
    const auto progress = hist.progress(1);
    ASSERT_TRUE(progress.has_value());
    EXPECT_EQ(progress->currentPage, 17);
    EXPECT_DOUBLE_EQ(progress->zoomLevel, 1.5);
    EXPECT_EQ(progress->readingLayout, QStringLiteral("single"));
    EXPECT_EQ(progress->zoomMode, QStringLiteral("fitPage"));
    EXPECT_EQ(progress->coverMode, QStringLiteral("auto"));
    EXPECT_EQ(progress->rotation, 0);
    EXPECT_EQ(progress->lastUpdated, utc(2023, 6, 1, 9));

    const auto bms = BookmarkRepository(&db).forDocument(1);
    ASSERT_EQ(bms.size(), 1);
    EXPECT_EQ(bms.first().pageNumber, 5);
    EXPECT_EQ(bms.first().title, QStringLiteral("Chapter 2"));

    EXPECT_EQ(SettingsRepository(&db).value(QStringLiteral("theme")), QVariant(QStringLiteral("dark")));
    ASSERT_EQ(hist.history(1).size(), 1);

    // The new columns are usable after migration.
    DocumentRecord updated = *doc;
    updated.fingerprint = QStringLiteral("abc123");
    EXPECT_EQ(lib.upsert(updated), 1);
    ASSERT_TRUE(lib.findByFingerprint(QStringLiteral("abc123")).has_value());
}

TEST(MigrationTest, FailedStepRollsBackAndLeavesPreviousVersion)
{
    const QString path = freshDbPath(QStringLiteral("migrate-fail"));
    {
        DatabaseManager db;
        ASSERT_TRUE(db.open(path, 1).ok());
        // Sabotage step 2: its CREATE INDEX will collide after the ALTER TABLE ran.
        execSql(db, QStringLiteral("CREATE INDEX idx_documents_fingerprint ON documents(title)"));
        execSql(db, QStringLiteral("INSERT INTO documents (file_path, date_added) VALUES ('/k.pdf', "
                                   "'2024-01-01T00:00:00.000Z')"));
    }
    {
        DatabaseManager db;
        const Result<void> r = db.open(path);
        ASSERT_FALSE(r.ok());
        EXPECT_EQ(r.code(), ErrorCode::DatabaseError);
        EXPECT_TRUE(r.error().message.contains(QStringLiteral("schema version 2"))) << r.error().message.toStdString();
        EXPECT_FALSE(db.lastError().isEmpty());
        EXPECT_FALSE(db.isOpen());
    }
    DatabaseManager db;
    ASSERT_TRUE(db.open(path, 1).ok());
    EXPECT_EQ(db.schemaVersion(), 1);
    // The ALTER TABLE of the failed step was rolled back.
    EXPECT_FALSE(columns(db, QStringLiteral("documents")).contains(QStringLiteral("fingerprint")));
    EXPECT_EQ(scalarInt(db, QStringLiteral("SELECT COUNT(*) FROM documents")), 1);
}

TEST(MigrationTest, NewerSchemaVersionIsRefused)
{
    const QString path = freshDbPath(QStringLiteral("newer"));
    {
        DatabaseManager db;
        ASSERT_TRUE(db.open(path).ok());
        execSql(db, QStringLiteral("PRAGMA user_version = %1").arg(DatabaseManager::kSchemaVersion + 1));
    }
    DatabaseManager db;
    const Result<void> r = db.open(path);
    ASSERT_FALSE(r.ok());
    EXPECT_EQ(r.code(), ErrorCode::DatabaseError);
    EXPECT_TRUE(r.error().message.contains(QStringLiteral("newer"))) << r.error().message.toStdString();
    EXPECT_TRUE(r.error().message.contains(QStringLiteral("downgrad"))) << r.error().message.toStdString();
    EXPECT_EQ(db.lastError(), r.error().message);
    EXPECT_FALSE(db.isOpen());
}

TEST(MigrationTest, OpeningCurrentDatabaseWithLowerTargetDoesNotDowngrade)
{
    const QString path = freshDbPath(QStringLiteral("no-downgrade"));
    {
        DatabaseManager db;
        ASSERT_TRUE(db.open(path).ok());
    }
    DatabaseManager db;
    ASSERT_TRUE(db.open(path, 1).ok());
    EXPECT_EQ(db.schemaVersion(), 2);
    EXPECT_TRUE(db.migrateTo(2).ok());
    EXPECT_EQ(db.migrateTo(3).code(), ErrorCode::InvalidArgument);
}

// ============================================================ error handling

TEST(DatabaseErrorTest, NonExistentDirectoryReturnsError)
{
    const QString path =
        test::TestEnvironment::instance().path() + QStringLiteral("/no-such-dir-xyz/deeper/flipx.sqlite3");
    DatabaseManager db;
    const Result<void> r = db.open(path);
    ASSERT_FALSE(r.ok());
    EXPECT_FALSE(r.error().message.isEmpty());
    EXPECT_FALSE(db.isOpen());
    EXPECT_FALSE(QFileInfo::exists(path));
}

TEST(DatabaseErrorTest, UnwritableLocationsReturnErrors)
{
    // A regular file used as the parent "directory".
    const QString blocker = test::tempFile(QStringLiteral("storage/blocker.txt"));
    {
        QFile f(blocker);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("not a directory");
    }
    DatabaseManager db;
    Result<void> r = db.open(blocker + QStringLiteral("/flipx.sqlite3"));
    EXPECT_FALSE(r.ok());
    EXPECT_FALSE(db.isOpen());

    // A directory as the database path.
    const QString dir = QFileInfo(blocker).absolutePath();
    r = db.open(dir);
    EXPECT_FALSE(r.ok());
    EXPECT_FALSE(db.isOpen());

    // A file that is not an SQLite database.
    const QString garbage = test::tempFile(QStringLiteral("storage/garbage.sqlite3"));
    {
        QFile f(garbage);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(QByteArray(4096, 'x'));
    }
    r = db.open(garbage);
    EXPECT_FALSE(r.ok());
    EXPECT_EQ(r.code(), ErrorCode::DatabaseError);
    EXPECT_FALSE(db.isOpen());

    // Empty path / invalid target version.
    EXPECT_EQ(db.open(QString()).code(), ErrorCode::InvalidArgument);
    EXPECT_EQ(db.open(QStringLiteral(":memory:"), 0).code(), ErrorCode::InvalidArgument);
    EXPECT_EQ(db.open(QStringLiteral(":memory:"), DatabaseManager::kSchemaVersion + 1).code(),
              ErrorCode::InvalidArgument);

    // The manager is still usable after failures.
    EXPECT_TRUE(db.open(QStringLiteral(":memory:")).ok());
}

TEST(DatabaseErrorTest, RepositoriesFailGracefullyWhenDatabaseIsClosed)
{
    DatabaseManager db; // never opened
    LibraryRepository lib(&db);
    ReadingHistoryRepository hist(&db);
    BookmarkRepository bms(&db);
    SettingsRepository settings(&db);

    EXPECT_EQ(lib.upsert(makeDoc(QStringLiteral("/a.pdf"))), -1);
    EXPECT_FALSE(lib.findById(1).has_value());
    EXPECT_FALSE(lib.findByPath(QStringLiteral("/a.pdf")).has_value());
    EXPECT_TRUE(lib.list().isEmpty());
    EXPECT_EQ(lib.count(), 0);
    EXPECT_FALSE(lib.remove(1));
    EXPECT_FALSE(lib.updatePath(1, QStringLiteral("/b.pdf")));

    ReadingProgress p;
    p.documentId = 1;
    EXPECT_FALSE(hist.saveProgress(p));
    EXPECT_FALSE(hist.progress(1).has_value());
    EXPECT_FALSE(hist.recordOpened(1, utc(2024, 1, 1)));
    EXPECT_TRUE(hist.recentDocuments(10).isEmpty());
    EXPECT_FALSE(hist.clearHistory());

    EXPECT_EQ(bms.add(1, 0, QStringLiteral("x")), -1);
    EXPECT_TRUE(bms.forDocument(1).isEmpty());

    EXPECT_FALSE(settings.save(QStringLiteral("k"), 1));
    EXPECT_TRUE(settings.loadAll().isEmpty());
    EXPECT_FALSE(db.transaction([] { return true; }));
    EXPECT_EQ(db.schemaVersion(), -1);
    EXPECT_FALSE(db.migrateTo(2).ok());
}

// ================================================================= library

TEST_F(StorageTest, UpsertInsertsThenUpdatesSamePathKeepingId)
{
    DocumentRecord rec = makeDoc(QStringLiteral("/books/dune.pdf"), QStringLiteral("Dune"),
                                 QStringLiteral("Frank Herbert"), utc(2024, 2, 3, 4, 5, 6));
    rec.coverPath = QStringLiteral("/covers/dune.png");
    rec.fingerprint = QStringLiteral("fp-dune");
    const qint64 id = library.upsert(rec);
    ASSERT_GT(id, 0);
    EXPECT_EQ(library.count(), 1);

    auto found = library.findById(id);
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->filePath, rec.filePath);
    EXPECT_EQ(found->title, rec.title);
    EXPECT_EQ(found->author, rec.author);
    EXPECT_EQ(found->pageCount, 10);
    EXPECT_EQ(found->fileSize, 1234);
    EXPECT_EQ(found->dateAdded, rec.dateAdded);
    EXPECT_FALSE(found->lastOpened.isValid());
    EXPECT_EQ(found->coverPath, rec.coverPath);
    EXPECT_EQ(found->fingerprint, rec.fingerprint);

    DocumentRecord changed = makeDoc(rec.filePath, QStringLiteral("Dune (Deluxe)"), QStringLiteral("F. Herbert"),
                                     utc(2025, 1, 1));
    changed.pageCount = 900;
    changed.fileSize = 5555;
    EXPECT_EQ(library.upsert(changed), id);
    EXPECT_EQ(library.count(), 1);

    found = library.findById(id);
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->title, QStringLiteral("Dune (Deluxe)"));
    EXPECT_EQ(found->author, QStringLiteral("F. Herbert"));
    EXPECT_EQ(found->pageCount, 900);
    EXPECT_EQ(found->fileSize, 5555);
    EXPECT_EQ(found->dateAdded, rec.dateAdded);         // original add date kept
    EXPECT_EQ(found->coverPath, rec.coverPath);         // empty cover keeps the existing one
    EXPECT_EQ(found->fingerprint, rec.fingerprint);     // empty fingerprint keeps the existing one

    EXPECT_EQ(library.upsert(makeDoc(QString())), -1);  // path required
}

TEST_F(StorageTest, FindByPathFingerprintAndId)
{
    const qint64 a = addDoc(QStringLiteral("/books/a.pdf"), QStringLiteral("A"));
    DocumentRecord b = makeDoc(QStringLiteral("/books/b.pdf"), QStringLiteral("B"));
    b.fingerprint = QStringLiteral("fp-b");
    const qint64 bId = library.upsert(b);

    ASSERT_TRUE(library.findByPath(QStringLiteral("/books/a.pdf")).has_value());
    EXPECT_EQ(library.findByPath(QStringLiteral("/books/a.pdf"))->id, a);
    EXPECT_EQ(library.findByPath(QStringLiteral("/books//./a.pdf"))->id, a); // cleaned
    EXPECT_FALSE(library.findByPath(QStringLiteral("/books/zzz.pdf")).has_value());
    ASSERT_TRUE(library.findByFingerprint(QStringLiteral("fp-b")).has_value());
    EXPECT_EQ(library.findByFingerprint(QStringLiteral("fp-b"))->id, bId);
    EXPECT_FALSE(library.findByFingerprint(QStringLiteral("nope")).has_value());
    EXPECT_FALSE(library.findByFingerprint(QString()).has_value()); // empty never matches
    EXPECT_FALSE(library.findById(9999).has_value());

    // Duplicate copies: the most recently opened copy wins.
    DocumentRecord copy = makeDoc(QStringLiteral("/other/b-copy.pdf"), QStringLiteral("B copy"));
    copy.fingerprint = QStringLiteral("fp-b");
    const qint64 copyId = library.upsert(copy);
    EXPECT_EQ(library.findByFingerprint(QStringLiteral("fp-b"))->id, bId);
    ASSERT_TRUE(library.updateLastOpened(copyId, utc(2024, 6, 1)));
    EXPECT_EQ(library.findByFingerprint(QStringLiteral("fp-b"))->id, copyId);
}

TEST_F(StorageTest, ListSortModes)
{
    const qint64 alpha = addDoc(QStringLiteral("/l/1.pdf"), QStringLiteral("beta"), QStringLiteral("zed"),
                                utc(2024, 1, 1));
    const qint64 beta = addDoc(QStringLiteral("/l/2.pdf"), QStringLiteral("Alpha"), QStringLiteral("Adams"),
                               utc(2024, 1, 3));
    const qint64 gamma = addDoc(QStringLiteral("/l/3.pdf"), QStringLiteral("Gamma"), QString(), utc(2024, 1, 2));
    const qint64 delta = addDoc(QStringLiteral("/l/4.pdf"), QStringLiteral("delta"), QStringLiteral("baker"),
                                utc(2024, 1, 4));
    Q_UNUSED(beta);
    Q_UNUSED(delta);
    ASSERT_TRUE(library.updateLastOpened(alpha, utc(2024, 3, 1)));
    ASSERT_TRUE(library.updateLastOpened(gamma, utc(2024, 3, 2)));

    // Recent: opened (newest first), then never opened by date added desc.
    EXPECT_EQ(titles(library.list(LibrarySort::Recent)),
              (QStringList{"Gamma", "beta", "delta", "Alpha"}));
    EXPECT_EQ(titles(library.list(LibrarySort::Title)), (QStringList{"Alpha", "beta", "delta", "Gamma"}));
    // Author: case-insensitive, unknown author last.
    EXPECT_EQ(titles(library.list(LibrarySort::Author)), (QStringList{"Alpha", "delta", "beta", "Gamma"}));
    EXPECT_EQ(titles(library.list(LibrarySort::Added)), (QStringList{"delta", "Alpha", "Gamma", "beta"}));
}

TEST_F(StorageTest, FilterIsCaseInsensitiveAndTreatsWildcardsLiterally)
{
    addDoc(QStringLiteral("/f/pure.pdf"), QStringLiteral("100% Pure"));
    addDoc(QStringLiteral("/f/snake.pdf"), QStringLiteral("Snake_case guide"));
    addDoc(QStringLiteral("/f/plain.pdf"), QStringLiteral("Plain"), QStringLiteral("J.R.R. Tolkien"));
    addDoc(QStringLiteral("/fantasy/hobbit_tale.pdf"), QStringLiteral("There and Back"));
    addDoc(QStringLiteral("/f/back\\slash.pdf"), QStringLiteral("Path with back\\slash"));
    addDoc(QStringLiteral("/f/u.pdf"), QStringLiteral("Über Alles"));

    EXPECT_EQ(titles(library.list(LibrarySort::Title, QStringLiteral("%"))), QStringList{"100% Pure"});
    EXPECT_EQ(titles(library.list(LibrarySort::Title, QStringLiteral("0%"))), QStringList{"100% Pure"});
    EXPECT_EQ(titles(library.list(LibrarySort::Title, QStringLiteral("e_c"))), QStringList{"Snake_case guide"});
    // "_" matches the title "Snake_case" and the file name "hobbit_tale.pdf" literally.
    EXPECT_EQ(titles(library.list(LibrarySort::Title, QStringLiteral("_"))),
              (QStringList{"Snake_case guide", "There and Back"}));
    EXPECT_EQ(titles(library.list(LibrarySort::Title, QStringLiteral("PLAIN"))), QStringList{"Plain"});
    EXPECT_EQ(titles(library.list(LibrarySort::Title, QStringLiteral("tolkien"))), QStringList{"Plain"});
    EXPECT_EQ(titles(library.list(LibrarySort::Title, QStringLiteral("HOBBIT"))), QStringList{"There and Back"});
    // Directory names are not part of the file name.
    EXPECT_TRUE(library.list(LibrarySort::Title, QStringLiteral("fantasy")).isEmpty());
    EXPECT_EQ(titles(library.list(LibrarySort::Title, QStringLiteral("k\\s"))),
              QStringList{"Path with back\\slash"});
    // Non-ASCII case folding.
    EXPECT_EQ(titles(library.list(LibrarySort::Title, QStringLiteral("über"))), QStringList{"Über Alles"});
    EXPECT_EQ(titles(library.list(LibrarySort::Title, QStringLiteral("ÜBER"))), QStringList{"Über Alles"});
    EXPECT_TRUE(library.list(LibrarySort::Title, QStringLiteral("nothing-matches")).isEmpty());
    EXPECT_EQ(library.list(LibrarySort::Title, QStringLiteral("  ")).size(), 6); // blank = no filter
}

TEST_F(StorageTest, RemoveDocumentCascadesToProgressBookmarksAndHistory)
{
    const qint64 keep = addDoc(QStringLiteral("/keep.pdf"), QStringLiteral("Keep"));
    const qint64 gone = addDoc(QStringLiteral("/gone.pdf"), QStringLiteral("Gone"));
    for (const qint64 id : {keep, gone}) {
        ReadingProgress p;
        p.documentId = id;
        p.currentPage = 3;
        ASSERT_TRUE(history.saveProgress(p));
        ASSERT_GT(bookmarks.add(id, 1, QStringLiteral("bm")), 0);
        ASSERT_TRUE(history.recordOpened(id, utc(2024, 5, 1)));
    }

    EXPECT_TRUE(library.remove(gone));
    EXPECT_FALSE(library.remove(gone)); // already gone
    EXPECT_FALSE(library.findById(gone).has_value());
    EXPECT_EQ(library.count(), 1);
    EXPECT_FALSE(history.progress(gone).has_value());
    EXPECT_TRUE(bookmarks.forDocument(gone).isEmpty());
    EXPECT_TRUE(history.history(gone).isEmpty());

    EXPECT_TRUE(history.progress(keep).has_value());
    EXPECT_EQ(bookmarks.forDocument(keep).size(), 1);
    EXPECT_EQ(history.history(keep).size(), 1);
    EXPECT_EQ(scalarInt(db, QStringLiteral("SELECT COUNT(*) FROM reading_history")), 1);
}

TEST_F(StorageTest, MissingDocumentIsStillListedAndCanBeRelinked)
{
    const QString missing = test::TestEnvironment::instance().path() + QStringLiteral("/moved-away/book.pdf");
    ASSERT_FALSE(QFileInfo::exists(missing));
    const qint64 id = addDoc(missing, QStringLiteral("Wandering Book"));
    const qint64 other = addDoc(QStringLiteral("/elsewhere/other.pdf"), QStringLiteral("Other"));
    ASSERT_GT(bookmarks.add(id, 7, QStringLiteral("kept")), 0);

    ASSERT_TRUE(library.findById(id).has_value());
    ASSERT_TRUE(library.findByPath(missing).has_value());
    EXPECT_EQ(library.list().size(), 2);

    const QString relinked = test::tempFile(QStringLiteral("storage/found/book.pdf"));
    EXPECT_TRUE(library.updatePath(id, relinked));
    EXPECT_FALSE(library.findByPath(missing).has_value());
    ASSERT_TRUE(library.findByPath(relinked).has_value());
    EXPECT_EQ(library.findByPath(relinked)->id, id);
    EXPECT_EQ(bookmarks.forDocument(id).size(), 1); // data follows the record

    // Relinking onto a path owned by another record violates uniqueness.
    EXPECT_FALSE(library.updatePath(id, QStringLiteral("/elsewhere/other.pdf")));
    EXPECT_EQ(library.findById(other)->filePath, QStringLiteral("/elsewhere/other.pdf"));
    EXPECT_FALSE(library.updatePath(id, QString()));
    EXPECT_FALSE(library.updatePath(424242, QStringLiteral("/x.pdf")));
}

TEST_F(StorageTest, UpdateCoverAndMetadata)
{
    const qint64 id = addDoc(QStringLiteral("/m.pdf"), QStringLiteral("Old"));
    EXPECT_TRUE(library.updateCover(id, QStringLiteral("/covers/m.png")));
    EXPECT_TRUE(library.updateMetadata(id, QStringLiteral("New"), QStringLiteral("Someone"), 321));
    const auto r = library.findById(id);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->coverPath, QStringLiteral("/covers/m.png"));
    EXPECT_EQ(r->title, QStringLiteral("New"));
    EXPECT_EQ(r->author, QStringLiteral("Someone"));
    EXPECT_EQ(r->pageCount, 321);
    EXPECT_TRUE(library.updateMetadata(id, QString(), QString(), -5)); // null strings / negative handled
    EXPECT_EQ(library.findById(id)->pageCount, 0);
    EXPECT_FALSE(library.updateCover(999, QStringLiteral("/x.png")));
}

// ================================================================ bookmarks

TEST_F(StorageTest, BookmarksAddRemoveRenameOrderAndFind)
{
    const qint64 doc = addDoc(QStringLiteral("/bm.pdf"), QStringLiteral("BM"));
    const qint64 b10 = bookmarks.add(doc, 10, QStringLiteral("Ten"));
    const qint64 b2 = bookmarks.add(doc, 2, QStringLiteral("Two"));
    const qint64 b5 = bookmarks.add(doc, 5, QString());
    ASSERT_GT(b10, 0);
    ASSERT_GT(b2, 0);
    ASSERT_GT(b5, 0);

    auto list = bookmarks.forDocument(doc);
    ASSERT_EQ(list.size(), 3);
    EXPECT_EQ(list[0].pageNumber, 2);
    EXPECT_EQ(list[1].pageNumber, 5);
    EXPECT_EQ(list[2].pageNumber, 10);
    EXPECT_EQ(list[0].id, b2);
    EXPECT_EQ(list[1].title, QString());
    EXPECT_EQ(list[2].documentId, doc);
    EXPECT_TRUE(list[0].createdAt.isValid());
    EXPECT_EQ(list[0].createdAt.timeSpec(), Qt::UTC);

    const auto found = bookmarks.find(doc, 5);
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->id, b5);
    EXPECT_FALSE(bookmarks.find(doc, 6).has_value());

    EXPECT_TRUE(bookmarks.rename(b5, QStringLiteral("Five")));
    EXPECT_EQ(bookmarks.find(doc, 5)->title, QStringLiteral("Five"));
    EXPECT_FALSE(bookmarks.rename(99999, QStringLiteral("x")));

    EXPECT_TRUE(bookmarks.remove(b2));
    EXPECT_FALSE(bookmarks.remove(b2));
    list = bookmarks.forDocument(doc);
    ASSERT_EQ(list.size(), 2);
    EXPECT_EQ(list[0].pageNumber, 5);

    // Same page twice keeps insertion order.
    const qint64 b10b = bookmarks.add(doc, 10, QStringLiteral("Ten again"));
    list = bookmarks.forDocument(doc);
    ASSERT_EQ(list.size(), 3);
    EXPECT_EQ(list[1].id, b10);
    EXPECT_EQ(list[2].id, b10b);
    EXPECT_EQ(bookmarks.find(doc, 10)->id, b10);

    // Invalid input and unknown documents are rejected.
    EXPECT_EQ(bookmarks.add(doc, -1, QStringLiteral("neg")), -1);
    EXPECT_EQ(bookmarks.add(424242, 1, QStringLiteral("orphan")), -1);

    EXPECT_TRUE(library.remove(doc));
    EXPECT_TRUE(bookmarks.forDocument(doc).isEmpty());
}

// ================================================================= progress

TEST_F(StorageTest, ProgressSaveRestoreAndUpsert)
{
    const qint64 doc = addDoc(QStringLiteral("/p.pdf"), QStringLiteral("P"));
    EXPECT_FALSE(history.progress(doc).has_value());

    ReadingProgress p;
    p.documentId = doc;
    p.currentPage = 12;
    p.zoomLevel = 1.75;
    p.readingLayout = QStringLiteral("double");
    p.zoomMode = QStringLiteral("custom");
    p.coverMode = QStringLiteral("coverAlone");
    p.rotation = 1;
    p.lastUpdated = utc(2024, 4, 1, 9, 30);
    ASSERT_TRUE(history.saveProgress(p));

    auto restored = history.progress(doc);
    ASSERT_TRUE(restored.has_value());
    EXPECT_EQ(restored->documentId, doc);
    EXPECT_EQ(restored->currentPage, 12);
    EXPECT_DOUBLE_EQ(restored->zoomLevel, 1.75);
    EXPECT_EQ(restored->readingLayout, QStringLiteral("double"));
    EXPECT_EQ(restored->zoomMode, QStringLiteral("custom"));
    EXPECT_EQ(restored->coverMode, QStringLiteral("coverAlone"));
    EXPECT_EQ(restored->rotation, 1);
    EXPECT_EQ(restored->lastUpdated, p.lastUpdated);

    // Upsert overwrites the single row.
    p.currentPage = 40;
    p.zoomMode = QStringLiteral("fitWidth");
    p.coverMode = QStringLiteral("noCover");
    p.rotation = 7; // normalised to 3 quarter turns
    p.readingLayout = QStringLiteral("continuous");
    p.lastUpdated = {}; // defaults to now
    ASSERT_TRUE(history.saveProgress(p));
    restored = history.progress(doc);
    ASSERT_TRUE(restored.has_value());
    EXPECT_EQ(restored->currentPage, 40);
    EXPECT_EQ(restored->zoomMode, QStringLiteral("fitWidth"));
    EXPECT_EQ(restored->coverMode, QStringLiteral("noCover"));
    EXPECT_EQ(restored->readingLayout, QStringLiteral("continuous"));
    EXPECT_EQ(restored->rotation, 3);
    EXPECT_TRUE(restored->lastUpdated.isValid());
    EXPECT_EQ(scalarInt(db, QStringLiteral("SELECT COUNT(*) FROM reading_progress")), 1);

    p.rotation = -1;
    ASSERT_TRUE(history.saveProgress(p));
    EXPECT_EQ(history.progress(doc)->rotation, 3);

    // Invalid input.
    ReadingProgress bad = p;
    bad.currentPage = -1;
    EXPECT_FALSE(history.saveProgress(bad));
    bad = p;
    bad.zoomLevel = 0.0;
    EXPECT_FALSE(history.saveProgress(bad));
    bad = p;
    bad.documentId = 999999; // foreign key
    EXPECT_FALSE(history.saveProgress(bad));
}

// ================================================================= settings

TEST_F(StorageTest, SettingsSaveAndLoadAllTyped)
{
    ASSERT_TRUE(settings.save(QStringLiteral("flag"), true));
    ASSERT_TRUE(settings.save(QStringLiteral("off"), false));
    ASSERT_TRUE(settings.save(QStringLiteral("count"), 42));
    ASSERT_TRUE(settings.save(QStringLiteral("negative"), -7));
    ASSERT_TRUE(settings.save(QStringLiteral("big"), qlonglong(1) << 40));
    ASSERT_TRUE(settings.save(QStringLiteral("ratio"), 0.35));
    ASSERT_TRUE(settings.save(QStringLiteral("whole"), 2.0));
    ASSERT_TRUE(settings.save(QStringLiteral("name"), QStringLiteral("He said \"hi\" \\ ü 日本")));
    ASSERT_TRUE(settings.save(QStringLiteral("numericText"), QStringLiteral("123")));
    ASSERT_TRUE(settings.save(QStringLiteral("color"), QColor(0x11, 0x22, 0x33, 0x80)));

    const QVariantMap all = settings.loadAll();
    EXPECT_EQ(all.size(), 10);
    EXPECT_EQ(all.value(QStringLiteral("flag")).typeId(), QMetaType::Bool);
    EXPECT_EQ(all.value(QStringLiteral("flag")).toBool(), true);
    EXPECT_EQ(all.value(QStringLiteral("off")).typeId(), QMetaType::Bool);
    EXPECT_EQ(all.value(QStringLiteral("off")).toBool(), false);
    EXPECT_EQ(all.value(QStringLiteral("count")).typeId(), QMetaType::Int);
    EXPECT_EQ(all.value(QStringLiteral("count")).toInt(), 42);
    EXPECT_EQ(all.value(QStringLiteral("negative")).toInt(), -7);
    EXPECT_EQ(all.value(QStringLiteral("big")).typeId(), QMetaType::LongLong);
    EXPECT_EQ(all.value(QStringLiteral("big")).toLongLong(), qlonglong(1) << 40);
    EXPECT_EQ(all.value(QStringLiteral("ratio")).typeId(), QMetaType::Double);
    EXPECT_DOUBLE_EQ(all.value(QStringLiteral("ratio")).toDouble(), 0.35);
    EXPECT_EQ(all.value(QStringLiteral("whole")).typeId(), QMetaType::Double);
    EXPECT_DOUBLE_EQ(all.value(QStringLiteral("whole")).toDouble(), 2.0);
    EXPECT_EQ(all.value(QStringLiteral("name")).typeId(), QMetaType::QString);
    EXPECT_EQ(all.value(QStringLiteral("name")).toString(), QStringLiteral("He said \"hi\" \\ ü 日本"));
    EXPECT_EQ(all.value(QStringLiteral("numericText")).typeId(), QMetaType::QString);
    EXPECT_EQ(all.value(QStringLiteral("color")).typeId(), QMetaType::QString);
    EXPECT_EQ(all.value(QStringLiteral("color")).toString(), QStringLiteral("#80112233"));
    EXPECT_EQ(QColor::fromString(all.value(QStringLiteral("color")).toString()), QColor(0x11, 0x22, 0x33, 0x80));

    // Stored text is JSON.
    EXPECT_EQ(scalarText(db, QStringLiteral("SELECT value FROM settings WHERE key = 'flag'")),
              QStringLiteral("true"));
    EXPECT_EQ(scalarText(db, QStringLiteral("SELECT value FROM settings WHERE key = 'color'")),
              QStringLiteral("\"#80112233\""));

    // Overwrite, single value, remove.
    ASSERT_TRUE(settings.save(QStringLiteral("count"), 43));
    EXPECT_EQ(settings.value(QStringLiteral("count")), QVariant(43));
    EXPECT_FALSE(settings.value(QStringLiteral("absent")).has_value());
    EXPECT_TRUE(settings.remove(QStringLiteral("count")));
    EXPECT_FALSE(settings.remove(QStringLiteral("count")));
    EXPECT_FALSE(settings.value(QStringLiteral("count")).has_value());

    // Unsupported values are rejected without touching the store.
    EXPECT_FALSE(settings.save(QStringLiteral("list"), QVariantList{1, 2}));
    EXPECT_FALSE(settings.save(QStringLiteral("nan"), std::numeric_limits<double>::quiet_NaN()));
    EXPECT_FALSE(settings.save(QStringLiteral("invalid"), QVariant()));
    EXPECT_FALSE(settings.save(QString(), 1));
    EXPECT_FALSE(settings.loadAll().contains(QStringLiteral("list")));

    // Values written by something else that are not JSON come back as text.
    execSql(db, QStringLiteral("INSERT INTO settings (key, value) VALUES ('legacy', 'not json')"));
    EXPECT_EQ(settings.value(QStringLiteral("legacy")), QVariant(QStringLiteral("not json")));
}

// ================================================================== history

TEST_F(StorageTest, RecordOpenedBumpsLastOpenedAndRecentIsDistinctNewestFirst)
{
    const qint64 a = addDoc(QStringLiteral("/h/a.pdf"), QStringLiteral("A"));
    const qint64 b = addDoc(QStringLiteral("/h/b.pdf"), QStringLiteral("B"));
    const qint64 c = addDoc(QStringLiteral("/h/c.pdf"), QStringLiteral("C"));

    ASSERT_TRUE(history.recordOpened(a, utc(2024, 1, 1, 10)));
    ASSERT_TRUE(history.recordOpened(b, utc(2024, 1, 2, 10)));
    ASSERT_TRUE(history.recordOpened(a, utc(2024, 1, 3, 10)));
    ASSERT_TRUE(history.recordOpened(c, utc(2024, 1, 1, 12)));

    EXPECT_EQ(library.findById(a)->lastOpened, utc(2024, 1, 3, 10));
    EXPECT_EQ(library.findById(b)->lastOpened, utc(2024, 1, 2, 10));

    const auto recent = history.recentDocuments(10);
    ASSERT_EQ(recent.size(), 3);
    EXPECT_EQ(recent[0].documentId, a);
    EXPECT_EQ(recent[0].openedAt, utc(2024, 1, 3, 10));
    EXPECT_EQ(recent[1].documentId, b);
    EXPECT_EQ(recent[2].documentId, c);

    const auto limited = history.recentDocuments(2);
    ASSERT_EQ(limited.size(), 2);
    EXPECT_EQ(limited[1].documentId, b);
    EXPECT_TRUE(history.recentDocuments(0).isEmpty());

    const auto aHistory = history.history(a);
    ASSERT_EQ(aHistory.size(), 2);
    EXPECT_EQ(aHistory[0].openedAt, utc(2024, 1, 3, 10));
    EXPECT_EQ(aHistory[1].openedAt, utc(2024, 1, 1, 10));

    // Library "Recent" order follows last_opened.
    EXPECT_EQ(titles(library.list(LibrarySort::Recent)), (QStringList{"A", "B", "C"}));

    // Unknown documents are rejected atomically (no history row written).
    EXPECT_FALSE(history.recordOpened(424242, utc(2024, 1, 4)));
    EXPECT_EQ(scalarInt(db, QStringLiteral("SELECT COUNT(*) FROM reading_history")), 4);

    // Invalid timestamp means "now".
    ASSERT_TRUE(history.recordOpened(c, QDateTime()));
    EXPECT_EQ(history.recentDocuments(1).first().documentId, c);
    EXPECT_GT(library.findById(c)->lastOpened, utc(2025, 1, 1));

    EXPECT_TRUE(history.clearHistory());
    EXPECT_TRUE(history.recentDocuments(10).isEmpty());
    EXPECT_TRUE(history.history(a).isEmpty());
    EXPECT_FALSE(library.findById(a)->lastOpened.isValid());
    EXPECT_EQ(library.count(), 3); // documents stay
}

TEST_F(StorageTest, DatesRoundTripAsIsoUtcWithMilliseconds)
{
    const QDateTime local(QDate(2024, 7, 8), QTime(9, 10, 11, 123), QTimeZone(3600 * 2));
    const qint64 id = addDoc(QStringLiteral("/d.pdf"), QStringLiteral("D"), {}, local);
    EXPECT_EQ(scalarText(db, QStringLiteral("SELECT date_added FROM documents WHERE id = %1").arg(id)),
              QStringLiteral("2024-07-08T07:10:11.123Z"));
    const auto r = library.findById(id);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->dateAdded, local);
    EXPECT_EQ(r->dateAdded.timeSpec(), Qt::UTC);
}
