#pragma once

#include "storage/Repositories.h"

#include <QFutureWatcher>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QUrl>

#include <memory>

namespace flipx {

// Imports PDF files into the library. Exposed as singleton `Importer`.
//
// For each file (run on a worker thread, one file at a time):
//   1. validate: exists, readable, has a PDF header;
//   2. open with PDFium (encrypted files are imported without opening:
//      title from file name, page count 0 until first successful open, no cover);
//   3. derive BookMetadata and the content fingerprint;
//   4. render page 0 to a cover PNG (max 360x480 px) in AppPaths::coversDir();
// then on the GUI thread insert/update the documents row (deduplicated by path,
// and by fingerprint: a moved file updates the existing entry's path).
// Directories in the URL list are scanned (non-recursively) for *.pdf.
class ImportController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(int pending READ pending NOTIFY progressChanged)
    Q_PROPERTY(int completed READ completed NOTIFY progressChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

public:
    explicit ImportController(LibraryRepository* library, QObject* parent = nullptr);
    ~ImportController() override; // waits for the running worker

    Q_INVOKABLE void importUrls(const QList<QUrl>& urls);
    Q_INVOKABLE void importPaths(const QStringList& paths);
    // Adds a single file synchronously-from-QML's-perspective: returns the
    // existing id if already in the library, otherwise queues it and returns -1.
    Q_INVOKABLE qint64 libraryIdForPath(const QString& path) const;
    // Accepts drag-and-drop payloads: true if any URL is a local PDF or folder.
    Q_INVOKABLE bool canImport(const QList<QUrl>& urls) const;

    bool busy() const { return m_busy; }
    int pending() const { return int(m_queue.size()); }
    int completed() const { return m_completed; }
    QString lastError() const { return m_lastError; }

    // Blocks until the queue is empty (tests only); processes events.
    bool waitForIdle(int timeoutMs);

    // Worker step, public for tests: everything except the database write.
    struct Prepared {
        QString filePath;
        DocumentRecord record;  // id = -1
        QString error;          // non-empty => import failed
        bool encrypted = false;
    };
    static Prepared prepare(const QString& filePath, const QString& coversDir);

signals:
    void busyChanged();
    void progressChanged();
    void lastErrorChanged();
    void imported(qint64 libraryId, const QString& filePath);
    void importFailed(const QString& filePath, const QString& reason);
    void finished(int importedCount, int failedCount);

private:
    void enqueue(const QStringList& paths);
    void startNext();
    void onPrepared();
    void beginBatch();
    void reportFailure(const QString& filePath, const QString& reason);
    // GUI-thread database write; returns the library id or -1.
    qint64 store(const Prepared& prepared, QString* error);

    LibraryRepository* m_library;
    QStringList m_queue;
    QString m_current; // file being prepared by the worker
    QFutureWatcher<Prepared>* m_watcher = nullptr;
    bool m_running = false;
    bool m_busy = false;
    int m_completed = 0;
    int m_failed = 0;
    int m_batchImported = 0;
    QString m_lastError;
};

} // namespace flipx
