#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

namespace flipx {

class ImportController;
class ReaderController;

// Application-level state shared with QML as the singleton `App`
// (module FlipX.Backend 1.0).
//
// QML contract:
//   properties  databaseError (string)  non-empty when the library database
//                                       could not be opened; the app then runs
//                                       with default, non-persistent settings
//               startupFile   (string)  absolute path given on the command line
//               captureMode   (bool)    --capture run (scripted screenshots)
//               openingFile   (bool)    a file handed to openFile() is being
//                                       imported before it opens
//   signals     requestScreen(name)     "library" | "reader" | "settings";
//                                       Main.qml switches to that screen
//   invokables  openFile(url)           imports into the library if needed,
//                                       then opens the book in the reader
//               openPath(path)          same, for a local path
//               quit()                  saves the reading position and quits
//
// Opening files: everything the user opens is tracked by the library. A file
// already in the library opens directly; otherwise it is imported through the
// ImportController and opened once the import finished. If the import fails
// the file is still handed to the reader, which reports why it cannot be
// read (or reads it without library tracking).
class AppState : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString databaseError READ databaseError NOTIFY databaseErrorChanged)
    Q_PROPERTY(QString startupFile READ startupFile NOTIFY startupFileChanged)
    Q_PROPERTY(bool captureMode READ captureMode NOTIFY captureModeChanged)
    Q_PROPERTY(bool openingFile READ openingFile NOTIFY openingFileChanged)

public:
    explicit AppState(QObject* parent = nullptr);
    ~AppState() override;

    QString databaseError() const { return m_databaseError; }
    void setDatabaseError(const QString& message);
    QString startupFile() const { return m_startupFile; }
    void setStartupFile(const QString& path);
    bool captureMode() const { return m_captureMode; }
    void setCaptureMode(bool on);
    bool openingFile() const { return !m_pendingPath.isEmpty(); }

    // Wires the services used by openFile(). Both must outlive this object
    // or be destroyed after it (Application guarantees the order).
    void setServices(ImportController* importer, ReaderController* reader);

    Q_INVOKABLE void openFile(const QUrl& url);
    Q_INVOKABLE void openPath(const QString& path);
    Q_INVOKABLE void quit();

    // Converts what QML passes as a "url" into a local path. Accepts file://
    // URLs, plain paths and Windows drive paths that QUrl parsed as a
    // one-letter scheme ("C:/books/a.pdf"). Returns "" for remote URLs.
    static QString localPathFromUrl(const QUrl& url);
    // Absolute, cleaned form used to compare paths.
    static QString normalizedPath(const QString& path);
    static bool samePath(const QString& a, const QString& b);

signals:
    void databaseErrorChanged();
    void startupFileChanged();
    void captureModeChanged();
    void openingFileChanged();
    void requestScreen(const QString& name);

private:
    void onImported(qint64 libraryId, const QString& filePath);
    void onImportFailed(const QString& filePath, const QString& reason);
    void onImportFinished();
    void setPending(const QString& path);
    void openPendingWithoutLibrary(const QString& why);

    QString m_databaseError;
    QString m_startupFile;
    bool m_captureMode = false;
    QPointer<ImportController> m_importer;
    QPointer<ReaderController> m_reader;
    QString m_pendingPath; // file waiting for its import to finish
};

} // namespace flipx
