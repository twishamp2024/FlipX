#include "AppState.h"

#include "core/Logger.h"
#include "library/ImportController.h"
#include "pdf/IPdfDocument.h"
#include "reader/ReaderController.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace flipx {

AppState::AppState(QObject* parent) : QObject(parent) {}

AppState::~AppState() = default;

void AppState::setDatabaseError(const QString& message)
{
    if (m_databaseError == message)
        return;
    m_databaseError = message;
    emit databaseErrorChanged();
}

void AppState::setStartupFile(const QString& path)
{
    const QString normalized = path.isEmpty() ? QString() : normalizedPath(path);
    if (m_startupFile == normalized)
        return;
    m_startupFile = normalized;
    emit startupFileChanged();
}

void AppState::setCaptureMode(bool on)
{
    if (m_captureMode == on)
        return;
    m_captureMode = on;
    emit captureModeChanged();
}

void AppState::setServices(ImportController* importer, ReaderController* reader)
{
    if (m_importer)
        disconnect(m_importer, nullptr, this, nullptr);
    m_importer = importer;
    m_reader = reader;
    if (!m_importer)
        return;
    connect(m_importer, &ImportController::imported, this, &AppState::onImported);
    connect(m_importer, &ImportController::importFailed, this, &AppState::onImportFailed);
    connect(m_importer, &ImportController::finished, this, &AppState::onImportFinished);
}

void AppState::openFile(const QUrl& url)
{
    const QString path = localPathFromUrl(url);
    if (path.isEmpty()) {
        qCWarning(lcApp) << "openFile: not a local file, ignored:" << url.toString(QUrl::RemoveUserInfo);
        return;
    }
    openPath(path);
}

void AppState::openPath(const QString& rawPath)
{
    if (rawPath.trimmed().isEmpty()) {
        qCWarning(lcApp) << "openPath: empty path ignored";
        return;
    }
    if (!m_importer || !m_reader) {
        qCWarning(lcApp) << "openPath: services not available yet, cannot open" << rawPath;
        return;
    }
    const QString path = normalizedPath(rawPath);

    const qint64 existing = m_importer->libraryIdForPath(path);
    if (existing >= 0) {
        qCInfo(lcApp) << "Opening library book" << existing << path;
        setPending({});
        m_reader->openDocument(existing);
        emit requestScreen(QStringLiteral("reader"));
        return;
    }

    const QFileInfo info(path);
    if (!info.exists() || !info.isFile() || !PdfDocumentFactory::looksLikePdf(path)) {
        // Not importable: let the reader attempt it so the user gets its
        // precise error message ("file not found", "not a PDF", ...).
        qCWarning(lcApp) << "openPath: not an importable PDF, handing to the reader:" << path;
        setPending({});
        m_reader->openPath(path);
        emit requestScreen(QStringLiteral("reader"));
        return;
    }

    qCInfo(lcApp) << "Importing before opening:" << path;
    setPending(path);
    m_importer->importPaths({path});
}

void AppState::quit()
{
    if (m_reader)
        m_reader->saveProgress();
    // Queued so the QML call that triggered it returns first.
    QMetaObject::invokeMethod(QCoreApplication::instance(), &QCoreApplication::quit, Qt::QueuedConnection);
}

QString AppState::localPathFromUrl(const QUrl& url)
{
    if (url.isEmpty())
        return {};
    if (url.isLocalFile())
        return url.toLocalFile();
    const QString scheme = url.scheme();
    if (scheme.isEmpty())
        return url.toString(QUrl::PreferLocalFile);
#ifdef Q_OS_WIN
    // "C:/books/a.pdf" given as a string is parsed with scheme "c".
    if (scheme.size() == 1 && scheme.at(0).isLetter())
        return QDir::fromNativeSeparators(url.toString(QUrl::PreferLocalFile));
#endif
    return {};
}

QString AppState::normalizedPath(const QString& path)
{
    return QDir::cleanPath(QFileInfo(QDir::fromNativeSeparators(path.trimmed())).absoluteFilePath());
}

bool AppState::samePath(const QString& a, const QString& b)
{
    if (a.isEmpty() || b.isEmpty())
        return false;
#ifdef Q_OS_WIN
    constexpr Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    constexpr Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
    if (normalizedPath(a).compare(normalizedPath(b), cs) == 0)
        return true;
    const QString ca = QFileInfo(a).canonicalFilePath();
    const QString cb = QFileInfo(b).canonicalFilePath();
    return !ca.isEmpty() && ca.compare(cb, cs) == 0;
}

void AppState::onImported(qint64 libraryId, const QString& filePath)
{
    if (m_pendingPath.isEmpty() || !samePath(filePath, m_pendingPath))
        return;
    qCInfo(lcApp) << "Imported" << filePath << "as library book" << libraryId << "- opening";
    setPending({});
    if (m_reader) {
        m_reader->openDocument(libraryId);
        emit requestScreen(QStringLiteral("reader"));
    }
}

void AppState::onImportFailed(const QString& filePath, const QString& reason)
{
    if (m_pendingPath.isEmpty() || !samePath(filePath, m_pendingPath))
        return;
    openPendingWithoutLibrary(reason);
}

void AppState::onImportFinished()
{
    if (m_pendingPath.isEmpty() || !m_importer)
        return;
    if (m_importer->busy() || m_importer->pending() > 0)
        return; // our file is still queued
    // The batch ended without a matching imported()/importFailed() (e.g. the
    // importer reported a canonicalised path we did not recognise).
    const qint64 id = m_importer->libraryIdForPath(m_pendingPath);
    if (id >= 0) {
        onImported(id, m_pendingPath);
        return;
    }
    openPendingWithoutLibrary(QStringLiteral("the import finished without a library entry"));
}

void AppState::setPending(const QString& path)
{
    if (m_pendingPath == path)
        return;
    const bool wasOpening = openingFile();
    m_pendingPath = path;
    if (wasOpening != openingFile())
        emit openingFileChanged();
}

void AppState::openPendingWithoutLibrary(const QString& why)
{
    const QString path = m_pendingPath;
    setPending({});
    if (path.isEmpty() || !m_reader)
        return;
    qCWarning(lcApp) << "Could not add" << path << "to the library (" << why << ") - opening it directly";
    m_reader->openPath(path);
    emit requestScreen(QStringLiteral("reader"));
}

} // namespace flipx
