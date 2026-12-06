// Library integration tests: ImportController against a real SQLite database
// and PDFium-opened fixture PDFs, LibraryManager and RecentBooksManager.
#include "library/BookMetadata.h"
#include "library/ImportController.h"
#include "library/LibraryManager.h"

#include "core/AppPaths.h"
#include "storage/DatabaseManager.h"
#include "storage/Repositories.h"

#include "PdfFixtureBuilder.h"
#include "TestHelpers.h"

#include <QAbstractItemModelTester>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSignalSpy>
#include <QTest>
#include <QTimeZone>

#include <memory>

using namespace flipx;

namespace {

constexpr int kImportTimeoutMs = 30000;

// Every test works in its own directory so file names never collide.
QString testPath(const QString& relative)
{
    return QDir::cleanPath(test::tempFile(QStringLiteral("library/%1/%2")
                                              .arg(QString::fromLatin1(QTest::currentTestFunction()), relative)));
}

// A sample book whose content (and therefore fingerprint and cover file name)
// is unique to `title`.
bool writeBook(const QString& path, const QString& title, const QString& author = {}, int pages = 6)
{
    PdfFixtureBuilder builder = PdfFixtureBuilder::sampleBook(pages);
    builder.setTitle(title);
    if (!author.isEmpty())
        builder.setAuthor(author);
    return builder.writeTo(path);
}

bool isInsideCoversDir(const QString& path)
{
    const QString covers = QFileInfo(AppPaths::coversDir()).canonicalFilePath();
    return !covers.isEmpty()
        && QFileInfo(QFileInfo(path).absolutePath()).canonicalFilePath().compare(covers, Qt::CaseInsensitive) == 0;
}

} // namespace

class TestLibrary : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<DatabaseManager> m_db;
    std::unique_ptr<LibraryRepository> m_library;
    std::unique_ptr<ReadingHistoryRepository> m_history;
    std::unique_ptr<ImportController> m_importer;

    // Imports synchronously; returns the library id of the last imported file
    // (or -1) and fails the test on timeout.
    qint64 importAndWait(const QStringList& paths, int* importedCount = nullptr, int* failedCount = nullptr)
    {
        QSignalSpy imported(m_importer.get(), &ImportController::imported);
        QSignalSpy failed(m_importer.get(), &ImportController::importFailed);
        QSignalSpy finished(m_importer.get(), &ImportController::finished);
        m_importer->importPaths(paths);
        if (!m_importer->waitForIdle(kImportTimeoutMs)) {
            qWarning("import did not finish in time");
            return -2;
        }
        if (importedCount)
            *importedCount = int(imported.count());
        if (failedCount)
            *failedCount = int(failed.count());
        if (finished.count() != 1)
            qWarning("expected exactly one finished() signal, got %d", int(finished.count()));
        return imported.isEmpty() ? -1 : imported.last().at(0).toLongLong();
    }

private slots:
    void initTestCase()
    {
        test::TestEnvironment::instance(); // AppPaths -> temp dir
        QVERIFY(QFileInfo(AppPaths::coversDir()).isDir());
    }

    void init()
    {
        m_db = std::make_unique<DatabaseManager>();
        const Result<void> opened = m_db->open(QStringLiteral(":memory:"));
        QVERIFY2(opened.ok(), qPrintable(opened.ok() ? QString() : opened.error().message));
        m_library = std::make_unique<LibraryRepository>(m_db.get());
        m_history = std::make_unique<ReadingHistoryRepository>(m_db.get());
        m_importer = std::make_unique<ImportController>(m_library.get());
    }

    void cleanup()
    {
        m_importer.reset(); // waits for a running worker
        m_history.reset();
        m_library.reset();
        m_db.reset();
    }

    // ------------------------------------------------------------ import

    void importsSampleBook()
    {
        const QString path = testPath(QStringLiteral("My_Sample-Book.pdf"));
        QVERIFY(writeBook(path, QStringLiteral("A Sample Book"), QStringLiteral("Jane Doe")));

        QSignalSpy busy(m_importer.get(), &ImportController::busyChanged);
        int imported = 0;
        int failed = 0;
        const qint64 id = importAndWait({path}, &imported, &failed);
        QCOMPARE(imported, 1);
        QCOMPARE(failed, 0);
        QVERIFY(id >= 0);
        QVERIFY(!m_importer->busy());
        QVERIFY(busy.count() >= 2); // went busy and idle again
        QCOMPARE(m_importer->pending(), 0);
        QCOMPARE(m_importer->completed(), 1);

        const auto record = m_library->findById(id);
        QVERIFY(record.has_value());
        QCOMPARE(record->filePath, QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
        QCOMPARE(record->title, QStringLiteral("A Sample Book"));
        QCOMPARE(record->author, QStringLiteral("Jane Doe"));
        QCOMPARE(record->pageCount, 6);
        QCOMPARE(record->fileSize, QFileInfo(path).size());
        QVERIFY(record->dateAdded.isValid());
        QVERIFY(!record->lastOpened.isValid());
        QCOMPARE(record->fingerprint, fingerprintFile(path));

        // Cover: <fingerprint>.png in the covers dir, fitted into 360x480.
        QVERIFY(!record->coverPath.isEmpty());
        QVERIFY(QFileInfo(record->coverPath).isFile());
        QVERIFY(isInsideCoversDir(record->coverPath));
        QCOMPARE(QFileInfo(record->coverPath).fileName(), record->fingerprint + QStringLiteral(".png"));
        const QImage cover(record->coverPath);
        QVERIFY(!cover.isNull());
        // US Letter (612x792 pt) fitted into 360x480 keeps its aspect ratio.
        QCOMPARE(cover.size(), QSize(360, 466));

        QCOMPARE(m_library->count(), 1);
        QCOMPARE(m_importer->libraryIdForPath(path), id);
    }

    void untitledPdfUsesFileName()
    {
        const QString path = testPath(QStringLiteral("the_hobbit-illustrated.pdf"));
        QVERIFY(writeBook(path, QStringLiteral("Untitled")));
        const qint64 id = importAndWait({path});
        QVERIFY(id >= 0);
        QCOMPARE(m_library->findById(id)->title, QStringLiteral("The Hobbit Illustrated"));
    }

    void duplicateImportDoesNotDuplicate()
    {
        const QString path = testPath(QStringLiteral("dup.pdf"));
        QVERIFY(writeBook(path, QStringLiteral("Duplicate Test Book")));
        const qint64 first = importAndWait({path});
        QVERIFY(first >= 0);
        const qint64 second = importAndWait({path});
        QCOMPARE(second, first);
        QCOMPARE(m_library->count(), 1);

        // Same path listed twice in one batch is queued once.
        int imported = 0;
        importAndWait({path, path}, &imported);
        QCOMPARE(imported, 1);
        QCOMPARE(m_library->count(), 1);

        // An identical copy at another, still existing location is
        // recognised by its fingerprint and not added again.
        const QString copy = testPath(QStringLiteral("copy of dup.pdf"));
        QVERIFY(QFile::copy(path, copy));
        QCOMPARE(importAndWait({copy}), first);
        QCOMPARE(m_library->count(), 1);
        QCOMPARE(m_library->findById(first)->filePath, QDir::cleanPath(path));
    }

    void movedFileUpdatesPath()
    {
        const QString oldPath = testPath(QStringLiteral("old/location.pdf"));
        const QString newPath = testPath(QStringLiteral("new/renamed book.pdf"));
        QVERIFY(writeBook(oldPath, QStringLiteral("Movable Book")));
        const qint64 id = importAndWait({oldPath});
        QVERIFY(id >= 0);
        QVERIFY(m_history->recordOpened(id, QDateTime::currentDateTimeUtc()));
        const QDateTime added = m_library->findById(id)->dateAdded;

        QDir().mkpath(QFileInfo(newPath).absolutePath());
        QVERIFY(QFile::rename(oldPath, newPath));
        QCOMPARE(importAndWait({newPath}), id);

        QCOMPARE(m_library->count(), 1);
        const auto record = m_library->findById(id);
        QVERIFY(record.has_value());
        QCOMPARE(record->filePath, QDir::cleanPath(newPath));
        QCOMPARE(record->title, QStringLiteral("Movable Book"));
        QCOMPARE(record->dateAdded, added);       // keeps its history
        QVERIFY(record->lastOpened.isValid());
        QVERIFY(!m_library->findByPath(QDir::cleanPath(oldPath)).has_value());
    }

    void encryptedFileImportedWithFileNameTitle()
    {
        const QString path = testPath(QStringLiteral("secret_diary.pdf"));
        PdfFixtureBuilder builder = PdfFixtureBuilder::sampleBook(3);
        builder.setTitle(QStringLiteral("Hidden Title"));
        builder.setEncryption(QStringLiteral("open-sesame"), QStringLiteral("owner"));
        QVERIFY(builder.writeTo(path));

        int failed = 0;
        const qint64 id = importAndWait({path}, nullptr, &failed);
        QCOMPARE(failed, 0);
        QVERIFY(id >= 0);
        const auto record = m_library->findById(id);
        QVERIFY(record.has_value());
        QCOMPARE(record->title, QStringLiteral("Secret Diary"));
        QCOMPARE(record->pageCount, 0);
        QVERIFY(record->coverPath.isEmpty());
        QVERIFY(!record->fingerprint.isEmpty());

        const ImportController::Prepared prepared =
            ImportController::prepare(path, AppPaths::coversDir());
        QVERIFY(prepared.error.isEmpty());
        QVERIFY(prepared.encrypted);
    }

    void invalidFilesAreRejected()
    {
        const QString garbage = testPath(QStringLiteral("garbage.pdf"));
        const QString empty = testPath(QStringLiteral("empty.pdf"));
        const QString text = testPath(QStringLiteral("notes.txt"));
        const QString missing = testPath(QStringLiteral("missing.pdf"));
        QVERIFY(PdfFixtures::writeGarbage(garbage));
        QVERIFY(PdfFixtures::writeEmpty(empty));
        {
            QFile f(text);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("just some notes, not a PDF\n");
        }

        QSignalSpy failedSpy(m_importer.get(), &ImportController::importFailed);
        QSignalSpy lastError(m_importer.get(), &ImportController::lastErrorChanged);
        QSignalSpy finished(m_importer.get(), &ImportController::finished);
        int imported = 0;
        int failed = 0;
        importAndWait({garbage, empty, text, missing}, &imported, &failed);
        QCOMPARE(imported, 0);
        QCOMPARE(failed, 4);
        QCOMPARE(m_library->count(), 0);
        QVERIFY(!m_importer->lastError().isEmpty());
        QVERIFY(lastError.count() >= 1);
        QCOMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(0).toInt(), 0);
        QCOMPARE(finished.at(0).at(1).toInt(), 4);

        for (const QList<QVariant>& args : std::as_const(failedSpy)) {
            QVERIFY(!args.at(1).toString().isEmpty()); // a reason is always given
        }
        QVERIFY(failedSpy.at(0).at(0).toString().endsWith(QStringLiteral("garbage.pdf")));
        QVERIFY(failedSpy.at(0).at(1).toString().contains(QStringLiteral("not a PDF")));

        // The worker step reports the same without touching the database.
        const ImportController::Prepared p = ImportController::prepare(text, AppPaths::coversDir());
        QVERIFY(!p.error.isEmpty());
        QVERIFY(p.record.coverPath.isEmpty());

        // Truncated / header-only files are rejected too, never crash.
        const QString truncated = testPath(QStringLiteral("truncated.pdf"));
        const QString headerOnly = testPath(QStringLiteral("header-only.pdf"));
        QVERIFY(PdfFixtures::writeTruncated(truncated));
        QVERIFY(PdfFixtures::writeHeaderOnly(headerOnly));
        importAndWait({headerOnly}, &imported, &failed);
        QCOMPARE(imported, 0);
        QCOMPARE(failed, 1);
        // PDFium may recover a truncated file; either way nothing crashes and
        // the result is consistent with the signals.
        importAndWait({truncated}, &imported, &failed);
        QCOMPARE(imported + failed, 1);
        QCOMPARE(m_library->count(), imported);
    }

    void nonLocalUrlsAreRejected()
    {
        QSignalSpy failedSpy(m_importer.get(), &ImportController::importFailed);
        m_importer->importUrls({QUrl(QStringLiteral("https://example.com/book.pdf"))});
        QVERIFY(m_importer->waitForIdle(kImportTimeoutMs));
        QCOMPARE(failedSpy.count(), 1);
        QCOMPARE(m_library->count(), 0);
        QVERIFY(!m_importer->canImport({QUrl(QStringLiteral("https://example.com/book.pdf"))}));
    }

    void directoryImportIsNonRecursive()
    {
        const QString dir = testPath(QStringLiteral("shelf"));
        QDir().mkpath(dir);
        QVERIFY(writeBook(dir + QStringLiteral("/alpha.pdf"), QStringLiteral("Alpha Volume")));
        QVERIFY(writeBook(dir + QStringLiteral("/BETA.PDF"), QStringLiteral("Beta Volume")));
        {
            QFile f(dir + QStringLiteral("/readme.txt"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("hello");
        }
        QDir().mkpath(dir + QStringLiteral("/nested"));
        QVERIFY(writeBook(dir + QStringLiteral("/nested/gamma.pdf"), QStringLiteral("Gamma Volume")));

        QVERIFY(m_importer->canImport({QUrl::fromLocalFile(dir)}));
        QSignalSpy importedSpy(m_importer.get(), &ImportController::imported);
        m_importer->importUrls({QUrl::fromLocalFile(dir)});
        QVERIFY(m_importer->waitForIdle(kImportTimeoutMs));
        QCOMPARE(importedSpy.count(), 2);
        QCOMPARE(m_library->count(), 2);
        QVERIFY(m_library->findByPath(QDir::cleanPath(dir + QStringLiteral("/alpha.pdf"))).has_value());
        QVERIFY(m_library->findByPath(QDir::cleanPath(dir + QStringLiteral("/BETA.PDF"))).has_value());
        QVERIFY(!m_library->findByPath(QDir::cleanPath(dir + QStringLiteral("/nested/gamma.pdf"))).has_value());

        // A folder without PDFs reports a failure.
        const QString emptyDir = testPath(QStringLiteral("empty-shelf"));
        QDir().mkpath(emptyDir);
        int imported = 0;
        int failed = 0;
        importAndWait({emptyDir}, &imported, &failed);
        QCOMPARE(imported, 0);
        QCOMPARE(failed, 1);
    }

    // ----------------------------------------------------- LibraryManager

    void managerSearchAndSort()
    {
        const QString a = testPath(QStringLiteral("a.pdf"));
        const QString b = testPath(QStringLiteral("b.pdf"));
        const QString c = testPath(QStringLiteral("c.pdf"));
        QVERIFY(writeBook(a, QStringLiteral("Zebra Stories"), QStringLiteral("Carol Author")));
        QVERIFY(writeBook(b, QStringLiteral("Apple Orchard"), QStringLiteral("Bob Writer")));
        QVERIFY(writeBook(c, QStringLiteral("Mango Tales"), QStringLiteral("Alice Poet")));
        int imported = 0;
        importAndWait({a, b, c}, &imported);
        QCOMPARE(imported, 3);

        LibraryManager manager(m_library.get(), m_history.get());
        QAbstractItemModelTester tester(&manager, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QCOMPARE(manager.rowCount(), 3);
        QCOMPARE(manager.totalCount(), 3);

        auto titles = [&manager] {
            QStringList out;
            for (int i = 0; i < manager.rowCount(); ++i)
                out << manager.data(manager.index(i), LibraryManager::TitleRole).toString();
            return out;
        };

        QSignalSpy sortChanged(&manager, &LibraryManager::sortModeChanged);
        manager.setSortMode(QStringLiteral("title"));
        QCOMPARE(sortChanged.count(), 1);
        QCOMPARE(titles(), (QStringList{"Apple Orchard", "Mango Tales", "Zebra Stories"}));
        manager.setSortMode(QStringLiteral("author"));
        QCOMPARE(titles(), (QStringList{"Mango Tales", "Apple Orchard", "Zebra Stories"}));
        manager.setSortMode(QStringLiteral("nonsense"));
        QCOMPARE(manager.sortMode(), QStringLiteral("author"));
        QCOMPARE(sortChanged.count(), 2);

        // "recent": opened books first, newest first.
        const qint64 mangoId = m_library->findByPath(QDir::cleanPath(c))->id;
        QVERIFY(m_history->recordOpened(mangoId, QDateTime::currentDateTimeUtc()));
        manager.setSortMode(QStringLiteral("recent"));
        QCOMPARE(titles().first(), QStringLiteral("Mango Tales"));
        manager.setSortMode(QStringLiteral("title"));

        QSignalSpy searchChanged(&manager, &LibraryManager::searchTextChanged);
        manager.setSearchText(QStringLiteral("ORCH"));
        QCOMPARE(searchChanged.count(), 1);
        QCOMPARE(titles(), (QStringList{"Apple Orchard"}));
        QCOMPARE(manager.rowCount(), 1);
        QCOMPARE(manager.totalCount(), 3);
        manager.setSearchText(QStringLiteral("poet")); // author match
        QCOMPARE(titles(), (QStringList{"Mango Tales"}));
        manager.setSearchText(QStringLiteral("a.pdf")); // file name match
        QCOMPARE(titles(), (QStringList{"Zebra Stories"}));
        manager.setSearchText(QStringLiteral("no such book"));
        QCOMPARE(manager.rowCount(), 0);
        manager.setSearchText(QString());
        QCOMPARE(manager.rowCount(), 3);

        // Roles.
        const int row = manager.rowOf(mangoId);
        QVERIFY(row >= 0);
        const QVariantMap entry = manager.get(row);
        QCOMPARE(entry.value(QStringLiteral("title")).toString(), QStringLiteral("Mango Tales"));
        QCOMPARE(entry.value(QStringLiteral("author")).toString(), QStringLiteral("Alice Poet"));
        QCOMPARE(entry.value(QStringLiteral("fileName")).toString(), QStringLiteral("c.pdf"));
        QCOMPARE(entry.value(QStringLiteral("pageCount")).toInt(), 6);
        QCOMPARE(entry.value(QStringLiteral("fileExists")).toBool(), true);
        QVERIFY(entry.value(QStringLiteral("coverUrl")).toString().startsWith(QStringLiteral("file:")));
        QCOMPARE(entry.value(QStringLiteral("lastOpenedText")).toString(), QStringLiteral("Just now"));
        QVERIFY(!entry.value(QStringLiteral("fileSizeText")).toString().isEmpty());
        QVERIFY(manager.get(-1).isEmpty());
        QVERIFY(manager.get(99).isEmpty());
        QCOMPARE(manager.roleNames().value(LibraryManager::FileExistsRole), QByteArray("fileExists"));
    }

    void managerRefreshEntryAndInsert()
    {
        const QString a = testPath(QStringLiteral("first.pdf"));
        const QString b = testPath(QStringLiteral("second.pdf"));
        QVERIFY(writeBook(a, QStringLiteral("First Refresh Book"), {}, 10));
        QVERIFY(writeBook(b, QStringLiteral("Second Refresh Book")));
        const qint64 idA = importAndWait({a});
        QVERIFY(idA >= 0);

        LibraryManager manager(m_library.get(), m_history.get());
        QAbstractItemModelTester tester(&manager, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QCOMPARE(manager.rowCount(), 1);

        // Progress saved -> refreshEntry emits dataChanged for that row only.
        QSignalSpy dataChanged(&manager, &QAbstractItemModel::dataChanged);
        QSignalSpy reset(&manager, &QAbstractItemModel::modelReset);
        ReadingProgress progress;
        progress.documentId = idA;
        progress.currentPage = 4;
        QVERIFY(m_history->saveProgress(progress));
        manager.refreshEntry(idA);
        QCOMPARE(dataChanged.count(), 1);
        QCOMPARE(reset.count(), 0);
        QCOMPARE(manager.data(manager.index(0), LibraryManager::CurrentPageRole).toInt(), 4);
        QVERIFY(qAbs(manager.data(manager.index(0), LibraryManager::ProgressRole).toReal() - 0.5) < 1e-9);

        // Unchanged entry: no notification.
        manager.refreshEntry(idA);
        QCOMPARE(dataChanged.count(), 1);

        // A newly imported book is inserted, not reset.
        QSignalSpy inserted(&manager, &QAbstractItemModel::rowsInserted);
        connect(m_importer.get(), &ImportController::imported, &manager, &LibraryManager::refreshEntry);
        const qint64 idB = importAndWait({b});
        QVERIFY(idB >= 0);
        QCOMPARE(manager.rowCount(), 2);
        QCOMPARE(inserted.count(), 1);
        QCOMPARE(reset.count(), 0);
    }

    void managerRemoveKeepsPdfDeletesCover()
    {
        const QString path = testPath(QStringLiteral("removable.pdf"));
        QVERIFY(writeBook(path, QStringLiteral("Removable Book")));
        const qint64 id = importAndWait({path});
        QVERIFY(id >= 0);
        const QString cover = m_library->findById(id)->coverPath;
        QVERIFY(QFileInfo(cover).isFile());

        LibraryManager manager(m_library.get(), m_history.get());
        QAbstractItemModelTester tester(&manager, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QCOMPARE(manager.rowCount(), 1);
        QSignalSpy removedRows(&manager, &QAbstractItemModel::rowsRemoved);
        QSignalSpy entryRemoved(&manager, &LibraryManager::entryRemoved);

        QVERIFY(manager.remove(id));
        QCOMPARE(manager.rowCount(), 0);
        QCOMPARE(removedRows.count(), 1);
        QCOMPARE(entryRemoved.count(), 1);
        QCOMPARE(entryRemoved.at(0).at(0).toLongLong(), id);
        QCOMPARE(m_library->count(), 0);
        QVERIFY(QFileInfo(path).isFile()); // the PDF is never touched
        QVERIFY(!QFileInfo::exists(cover));

        QVERIFY(!manager.remove(id)); // already gone
    }

    void removeNeverDeletesFilesOutsideCoversDir()
    {
        // A tampered database row pointing the cover at the PDF itself (or any
        // other file) must not make FlipX delete it.
        const QString path = testPath(QStringLiteral("precious.pdf"));
        const QString precious = testPath(QStringLiteral("precious-cover.png"));
        QVERIFY(writeBook(path, QStringLiteral("Precious Book")));
        QImage(8, 8, QImage::Format_RGB32).save(precious, "PNG");
        const qint64 id = importAndWait({path});
        QVERIFY(id >= 0);
        const QString realCover = m_library->findById(id)->coverPath;
        QVERIFY(m_library->updateCover(id, precious));

        LibraryManager manager(m_library.get(), m_history.get());
        QVERIFY(manager.remove(id));
        QVERIFY(QFileInfo(path).isFile());
        QVERIFY(QFileInfo(precious).isFile());
        QFile::remove(realCover); // tidy up the orphaned cover of this test
    }

    void missingFileFlaggedAndLocate()
    {
        const QString path = testPath(QStringLiteral("wanderer.pdf"));
        const QString moved = testPath(QStringLiteral("elsewhere/wanderer moved.pdf"));
        QVERIFY(writeBook(path, QStringLiteral("Wandering Book")));
        const qint64 id = importAndWait({path});
        QVERIFY(id >= 0);

        LibraryManager manager(m_library.get(), m_history.get());
        QAbstractItemModelTester tester(&manager, QAbstractItemModelTester::FailureReportingMode::QtTest);
        const int row = manager.rowOf(id);
        QVERIFY(row >= 0);
        QCOMPARE(manager.data(manager.index(row), LibraryManager::FileExistsRole).toBool(), true);

        QDir().mkpath(QFileInfo(moved).absolutePath());
        QVERIFY(QFile::rename(path, moved));
        QSignalSpy dataChanged(&manager, &QAbstractItemModel::dataChanged);
        manager.refresh();
        QCOMPARE(dataChanged.count(), 1);
        QCOMPARE(manager.data(manager.index(manager.rowOf(id)), LibraryManager::FileExistsRole).toBool(), false);

        // Invalid targets are refused with a message; the entry is unchanged.
        const QString garbage = testPath(QStringLiteral("garbage.pdf"));
        QVERIFY(PdfFixtures::writeGarbage(garbage));
        QVERIFY(!manager.locate(id, QUrl::fromLocalFile(garbage)).isEmpty());
        QVERIFY(!manager.locate(id, QUrl::fromLocalFile(testPath(QStringLiteral("nope.pdf")))).isEmpty());
        QVERIFY(!manager.locate(id, QUrl(QStringLiteral("https://example.com/x.pdf"))).isEmpty());
        QVERIFY(!manager.locate(-42, QUrl::fromLocalFile(moved)).isEmpty());
        QCOMPARE(m_library->findById(id)->filePath, QDir::cleanPath(path));

        QCOMPARE(manager.locate(id, QUrl::fromLocalFile(moved)), QString());
        QCOMPARE(m_library->findById(id)->filePath, QDir::cleanPath(moved));
        QCOMPARE(manager.data(manager.index(manager.rowOf(id)), LibraryManager::FileExistsRole).toBool(), true);
        QCOMPARE(manager.data(manager.index(manager.rowOf(id)), LibraryManager::FilePathRole).toString(),
                 QDir::cleanPath(moved));
    }

    void formatting()
    {
        QCOMPARE(LibraryManager::formatFileSize(0), QStringLiteral("0 KB"));
        QCOMPARE(LibraryManager::formatFileSize(500), QStringLiteral("500 bytes"));
        QCOMPARE(LibraryManager::formatFileSize(842 * 1024), QStringLiteral("842 KB"));
        QCOMPARE(LibraryManager::formatFileSize(qint64(2.4 * 1024 * 1024)), QStringLiteral("2.4 MB"));
        QCOMPARE(LibraryManager::formatFileSize(qint64(3) * 1024 * 1024 * 1024), QStringLiteral("3.0 GB"));

        const QDateTime now = QDateTime::currentDateTime();
        QCOMPARE(LibraryManager::formatRelativeDate(QDateTime()), QStringLiteral("Never"));
        QCOMPARE(LibraryManager::formatRelativeDate(now.addSecs(-5)), QStringLiteral("Just now"));
        QCOMPARE(LibraryManager::formatRelativeDate(now.addSecs(-5).toUTC()), QStringLiteral("Just now"));
        if (now.time() > QTime(0, 5)) // "Today" needs a time earlier today
            QCOMPARE(LibraryManager::formatRelativeDate(now.addSecs(-120)), QStringLiteral("Today"));
        QCOMPARE(LibraryManager::formatRelativeDate(QDateTime(now.date().addDays(-1), QTime(12, 0))),
                 QStringLiteral("Yesterday"));
        QCOMPARE(LibraryManager::formatRelativeDate(QDateTime(now.date().addDays(-3), QTime(12, 0))),
                 QStringLiteral("3 days ago"));
        const QDate old = now.date().addDays(-40);
        QCOMPARE(LibraryManager::formatRelativeDate(QDateTime(old, QTime(12, 0))),
                 QLocale().toString(old, QLocale::ShortFormat));
    }

    // -------------------------------------------------- RecentBooksManager

    void recentBooksOrderingAndMissingFiles()
    {
        QStringList paths;
        QList<qint64> ids;
        for (int i = 0; i < 4; ++i) {
            const QString p = testPath(QStringLiteral("recent-%1.pdf").arg(i));
            QVERIFY(writeBook(p, QStringLiteral("Recent Book %1").arg(i)));
            paths << p;
        }
        int imported = 0;
        importAndWait(paths, &imported);
        QCOMPARE(imported, 4);
        for (const QString& p : std::as_const(paths))
            ids << m_library->findByPath(QDir::cleanPath(p))->id;

        // Opened in the order 0, 1, 2, 3, then 1 again (newest).
        const QDateTime base(QDate(2024, 5, 1), QTime(10, 0), QTimeZone::UTC);
        QVERIFY(m_history->recordOpened(ids[0], base));
        QVERIFY(m_history->recordOpened(ids[1], base.addSecs(60)));
        QVERIFY(m_history->recordOpened(ids[2], base.addSecs(120)));
        QVERIFY(m_history->recordOpened(ids[3], base.addSecs(180)));
        QVERIFY(m_history->recordOpened(ids[1], base.addSecs(240)));

        RecentBooksManager recent(m_library.get(), m_history.get());
        QAbstractItemModelTester tester(&recent, QAbstractItemModelTester::FailureReportingMode::QtTest);
        auto order = [&recent] {
            QList<qint64> out;
            for (int i = 0; i < recent.rowCount(); ++i)
                out << recent.data(recent.index(i), LibraryManager::LibraryIdRole).toLongLong();
            return out;
        };
        QCOMPARE(order(), (QList<qint64>{ids[1], ids[3], ids[2], ids[0]}));

        // Files missing on disk are skipped; the limit is honoured.
        QVERIFY(QFile::rename(paths[3], paths[3] + QStringLiteral(".gone")));
        recent.refresh();
        QCOMPARE(order(), (QList<qint64>{ids[1], ids[2], ids[0]}));

        QSignalSpy countChanged(&recent, &RecentBooksManager::countChanged);
        recent.setLimit(2);
        QCOMPARE(recent.limit(), 2);
        QVERIFY(countChanged.count() >= 1);
        QCOMPARE(order(), (QList<qint64>{ids[1], ids[2]}));
        QCOMPARE(recent.roleNames(), LibraryManager(m_library.get(), m_history.get()).roleNames());

        QVERIFY(recent.clearHistory());
        QCOMPARE(recent.rowCount(), 0);
    }
};

QTEST_MAIN(TestLibrary)
#include "tst_library.moc"
