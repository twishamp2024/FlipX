#include "ImportController.h"

#include "BookMetadata.h"
#include "LibraryRoles.h"

#include "core/AppPaths.h"
#include "core/Logger.h"
#include "pdf/IPdfDocument.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QImage>
#include <QSaveFile>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>

namespace flipx {

namespace {

constexpr int kCoverMaxWidth = 360;
constexpr int kCoverMaxHeight = 480;

#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
constexpr Qt::CaseSensitivity kPathCase = Qt::CaseInsensitive;
#else
constexpr Qt::CaseSensitivity kPathCase = Qt::CaseSensitive;
#endif

QString cleanAbsolute(const QString& path)
{
    if (path.isEmpty())
        return {};
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

bool hasPdfSuffix(const QFileInfo& info)
{
    return info.suffix().compare(QLatin1String("pdf"), Qt::CaseInsensitive) == 0;
}

// Renders page 0 into <coversDir>/<fingerprint>.png, fitting the page inside
// kCoverMaxWidth x kCoverMaxHeight while keeping its aspect ratio. Returns
// the PNG path, or an empty string when rendering/saving failed (the import
// itself still succeeds; the library shows a placeholder).
QString renderCover(IPdfDocument& doc, const QString& fingerprint, const QString& coversDir)
{
    if (doc.pageCount() <= 0 || fingerprint.isEmpty() || coversDir.isEmpty())
        return {};

    QSizeF pageSize = doc.page(0).sizePoints;
    if (!(pageSize.width() > 0.0) || !(pageSize.height() > 0.0))
        pageSize = QSizeF(612, 792); // US Letter fallback for broken page boxes
    const qreal scale =
        qMin(qreal(kCoverMaxWidth) / pageSize.width(), qreal(kCoverMaxHeight) / pageSize.height());
    const QSize pixelSize(qBound(1, qRound(pageSize.width() * scale), kCoverMaxWidth),
                          qBound(1, qRound(pageSize.height() * scale), kCoverMaxHeight));

    RenderOptions options;
    options.pixelSize = pixelSize;
    options.annotations = true;
    options.background = Qt::white;
    Result<QImage> rendered = doc.renderPage(0, options);
    if (!rendered) {
        qCWarning(lcLibrary) << "Cover rendering failed for" << doc.filePath() << "-"
                             << rendered.error().message;
        return {};
    }

    if (!QDir().mkpath(coversDir)) {
        qCWarning(lcLibrary) << "Cannot create covers directory" << coversDir;
        return {};
    }
    const QString coverPath = QDir(coversDir).filePath(fingerprint + QStringLiteral(".png"));
    // Pages are rendered on an opaque background: drop the alpha channel to
    // keep the PNG small.
    const QImage image = rendered.value().convertToFormat(QImage::Format_RGB32);
    QSaveFile file(coverPath);
    if (!file.open(QIODevice::WriteOnly) || !image.save(&file, "PNG") || !file.commit()) {
        qCWarning(lcLibrary) << "Cannot write cover" << coverPath << "-" << file.errorString();
        return {};
    }
    return coverPath;
}

} // namespace

ImportController::ImportController(LibraryRepository* library, QObject* parent)
    : QObject(parent), m_library(library), m_watcher(new QFutureWatcher<Prepared>(this))
{
    connect(m_watcher, &QFutureWatcher<Prepared>::finished, this, &ImportController::onPrepared);
}

ImportController::~ImportController()
{
    m_queue.clear();
    if (m_watcher) {
        disconnect(m_watcher, nullptr, this, nullptr);
        // The worker only touches its own data and the covers directory;
        // wait so it never outlives the process' Qt objects.
        m_watcher->waitForFinished();
    }
}

// ----------------------------------------------------------------- worker

ImportController::Prepared ImportController::prepare(const QString& filePath, const QString& coversDir)
{
    Prepared out;
    out.filePath = cleanAbsolute(filePath);
    out.record.id = -1;
    out.record.filePath = out.filePath;

    if (filePath.trimmed().isEmpty()) {
        out.error = tr("No file was given.");
        return out;
    }
    const QFileInfo info(out.filePath);
    if (!info.exists()) {
        out.error = tr("The file does not exist.");
        return out;
    }
    if (info.isDir()) {
        out.error = tr("This is a folder, not a PDF file.");
        return out;
    }
    if (!info.isFile()) {
        out.error = tr("This is not a regular file.");
        return out;
    }
    if (!info.isReadable()) {
        out.error = tr("The file cannot be read (permission denied).");
        return out;
    }
    if (info.size() == 0) {
        out.error = tr("The file is empty.");
        return out;
    }
    if (!PdfDocumentFactory::looksLikePdf(out.filePath)) {
        out.error = tr("This file is not a PDF document.");
        return out;
    }

    const QString fingerprint = fingerprintFile(out.filePath);
    if (fingerprint.isEmpty()) {
        out.error = tr("The file could not be read.");
        return out;
    }
    out.record.fingerprint = fingerprint;
    out.record.fileSize = info.size();
    out.record.dateAdded = QDateTime::currentDateTimeUtc();

    Result<PdfDocumentPtr> opened = PdfDocumentFactory::open(out.filePath);
    if (!opened) {
        switch (opened.code()) {
        case ErrorCode::PasswordRequired:
        case ErrorCode::IncorrectPassword:
        case ErrorCode::UnsupportedSecurity:
            // Protected: imported without its content. Title from the file
            // name, page count 0 until the reader opens it successfully.
            out.encrypted = true;
            out.record.title = BookMetadata::titleFromFileName(out.filePath);
            out.record.pageCount = 0;
            qCInfo(lcLibrary) << "Importing protected PDF without metadata:" << out.filePath;
            return out;
        default:
            // The engine's message (with the full path) goes to the log; the
            // user-facing reason stays short.
            qCInfo(lcLibrary) << "Cannot open" << out.filePath << "-" << opened.error().message;
            out.error = tr("The PDF could not be opened: %1").arg(describe(opened.code()));
            return out;
        }
    }

    const PdfDocumentPtr doc = opened.value();
    if (!doc || doc->pageCount() <= 0) {
        out.error = tr("The PDF does not contain any pages.");
        return out;
    }

    PdfMetadata pdfMeta = doc->metadata();
    if (pdfMeta.pageCount <= 0)
        pdfMeta.pageCount = doc->pageCount();
    const BookMetadata meta = BookMetadata::fromPdf(pdfMeta, out.filePath);
    out.record.title = meta.title;
    out.record.author = meta.author;
    out.record.pageCount = doc->pageCount();
    out.record.coverPath = renderCover(*doc, fingerprint, coversDir);
    return out;
}

// ------------------------------------------------------------- GUI thread

void ImportController::importUrls(const QList<QUrl>& urls)
{
    if (urls.isEmpty())
        return;
    QStringList paths;
    QStringList rejected;
    for (const QUrl& url : urls) {
        if (url.isLocalFile())
            paths.append(url.toLocalFile());
        else if (url.scheme().isEmpty() && !url.isEmpty())
            paths.append(url.toString(QUrl::PreferLocalFile));
        else
            rejected.append(url.toDisplayString());
    }
    beginBatch();
    for (const QString& r : std::as_const(rejected))
        reportFailure(r, tr("Only local files can be imported."));
    enqueue(paths);
}

void ImportController::importPaths(const QStringList& paths)
{
    if (paths.isEmpty())
        return;
    beginBatch();
    enqueue(paths);
}

qint64 ImportController::libraryIdForPath(const QString& path) const
{
    const QString clean = cleanAbsolute(path);
    if (clean.isEmpty())
        return -1;
    if (m_library) {
        if (const auto existing = m_library->findByPath(clean))
            return existing->id;
    }
    if (QFileInfo(clean).isFile()) {
        // Queue the import on the next event-loop iteration. The object is
        // never actually const (QML singleton), so the cast is well-defined.
        auto* self = const_cast<ImportController*>(this);
        QMetaObject::invokeMethod(self, [self, clean] { self->importPaths({clean}); }, Qt::QueuedConnection);
    }
    return -1;
}

bool ImportController::canImport(const QList<QUrl>& urls) const
{
    for (const QUrl& url : urls) {
        if (!url.isLocalFile())
            continue;
        const QFileInfo info(url.toLocalFile());
        if (info.isDir())
            return true;
        if (info.isFile() && (hasPdfSuffix(info) || PdfDocumentFactory::looksLikePdf(info.absoluteFilePath())))
            return true;
    }
    return false;
}

bool ImportController::waitForIdle(int timeoutMs)
{
    const QDeadlineTimer deadline(qMax(0, timeoutMs));
    while (m_busy && !deadline.hasExpired()) {
        QEventLoop loop;
        QTimer tick;
        tick.setSingleShot(true);
        connect(&tick, &QTimer::timeout, &loop, &QEventLoop::quit);
        connect(this, &ImportController::progressChanged, &loop, &QEventLoop::quit);
        connect(this, &ImportController::busyChanged, &loop, &QEventLoop::quit);
        tick.start(int(std::clamp<qint64>(deadline.remainingTime(), 1, 50)));
        loop.exec();
    }
    return !m_busy;
}

void ImportController::beginBatch()
{
    if (m_busy)
        return;
    m_busy = true;
    m_completed = 0;
    m_failed = 0;
    m_batchImported = 0;
    if (!m_lastError.isEmpty()) {
        m_lastError.clear();
        emit lastErrorChanged();
    }
    emit busyChanged();
    emit progressChanged();
}

void ImportController::enqueue(const QStringList& paths)
{
    auto alreadyQueued = [this](const QString& p) {
        if (!m_current.isEmpty() && m_current.compare(p, kPathCase) == 0)
            return true;
        for (const QString& q : std::as_const(m_queue)) {
            if (q.compare(p, kPathCase) == 0)
                return true;
        }
        return false;
    };

    for (const QString& raw : paths) {
        if (raw.trimmed().isEmpty())
            continue;
        const QString path = cleanAbsolute(raw);
        const QFileInfo info(path);
        if (info.isDir()) {
            // Non-recursive scan for *.pdf (case-insensitive), sorted by name.
            const QDir dir(path);
            const QFileInfoList entries =
                dir.entryInfoList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
            int found = 0;
            for (const QFileInfo& entry : entries) {
                if (!hasPdfSuffix(entry))
                    continue;
                const QString file = cleanAbsolute(entry.absoluteFilePath());
                ++found;
                if (!alreadyQueued(file))
                    m_queue.append(file);
            }
            if (found == 0)
                reportFailure(path, tr("The folder does not contain any PDF files."));
            continue;
        }
        if (!alreadyQueued(path))
            m_queue.append(path);
    }
    emit progressChanged();
    startNext();
}

void ImportController::startNext()
{
    if (m_running)
        return;
    if (m_queue.isEmpty()) {
        if (m_busy) {
            m_busy = false;
            emit busyChanged();
            qCInfo(lcLibrary) << "Import finished:" << m_batchImported << "imported," << m_failed << "failed";
            emit finished(m_batchImported, m_failed);
        }
        return;
    }
    m_current = m_queue.takeFirst();
    m_running = true;
    emit progressChanged();
    m_watcher->setFuture(QtConcurrent::run(&ImportController::prepare, m_current, AppPaths::coversDir()));
}

void ImportController::onPrepared()
{
    m_running = false;
    const QString current = m_current;
    m_current.clear();

    const QFuture<Prepared> future = m_watcher->future();
    if (future.isCanceled() || future.resultCount() == 0) {
        reportFailure(current, tr("The import was interrupted."));
    } else {
        const Prepared prepared = future.result();
        if (!prepared.error.isEmpty()) {
            reportFailure(prepared.filePath.isEmpty() ? current : prepared.filePath, prepared.error);
        } else {
            QString error;
            const qint64 id = store(prepared, &error);
            if (id < 0) {
                reportFailure(prepared.filePath, error);
            } else {
                ++m_completed;
                ++m_batchImported;
                emit imported(id, prepared.filePath);
                emit progressChanged();
            }
        }
    }
    startNext();
}

qint64 ImportController::store(const Prepared& prepared, QString* error)
{
    if (!m_library) {
        *error = tr("The library database is not available.");
        return -1;
    }

    DocumentRecord record = prepared.record;
    record.id = -1;

    std::optional<DocumentRecord> existing = m_library->findByPath(record.filePath);
    bool relink = false;
    if (!existing && !record.fingerprint.isEmpty()) {
        if (auto byContent = m_library->findByFingerprint(record.fingerprint)) {
            if (!QFileInfo::exists(byContent->filePath)) {
                // Same content, old location gone: the file was moved/renamed.
                existing = std::move(byContent);
                relink = true;
            } else {
                // An identical copy at another (still existing) location is
                // already in the library: do not add a duplicate entry.
                qCInfo(lcLibrary) << record.filePath << "is a copy of library entry" << byContent->id
                                  << byContent->filePath << "- not adding a duplicate";
                return byContent->id;
            }
        }
    }

    if (existing) {
        record.id = existing->id;
        if (existing->dateAdded.isValid())
            record.dateAdded = existing->dateAdded;
        record.lastOpened = existing->lastOpened;
        if (prepared.encrypted) {
            // Nothing could be read from the file: keep what we already know.
            if (!existing->title.isEmpty())
                record.title = existing->title;
            record.author = existing->author;
            record.pageCount = existing->pageCount;
            record.coverPath = existing->coverPath;
        } else if (record.coverPath.isEmpty()) {
            record.coverPath = existing->coverPath;
        }
        if (relink) {
            if (!m_library->updatePath(existing->id, record.filePath)) {
                *error = tr("The library entry could not be updated.");
                return -1;
            }
            qCInfo(lcLibrary) << "Relinked moved file" << existing->filePath << "->" << record.filePath;
        }
    }

    const qint64 id = m_library->upsert(record);
    if (id < 0) {
        *error = tr("The book could not be saved to the library database.");
        return -1;
    }
    // The content changed (new fingerprint => new cover file): drop the old
    // cover, but only once the row points at the new one.
    if (existing && !existing->coverPath.isEmpty() && !record.coverPath.isEmpty()
        && existing->coverPath != record.coverPath)
        detail::deleteCoverFile(existing->coverPath);
    qCInfo(lcLibrary) << "Imported" << record.filePath << "as" << id << "(" << record.title << ")";
    return id;
}

void ImportController::reportFailure(const QString& filePath, const QString& reason)
{
    ++m_failed;
    ++m_completed;
    const QString name = QFileInfo(filePath).fileName().isEmpty() ? filePath : QFileInfo(filePath).fileName();
    m_lastError = tr("%1: %2").arg(name, reason);
    qCWarning(lcLibrary) << "Import failed:" << filePath << "-" << reason;
    emit lastErrorChanged();
    emit importFailed(filePath, reason);
    emit progressChanged();
}

} // namespace flipx
