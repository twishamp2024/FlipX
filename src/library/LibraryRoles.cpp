#include "LibraryRoles.h"

#include "LibraryManager.h"

#include "core/AppPaths.h"
#include "core/Logger.h"

#include <QFile>
#include <QFileInfo>
#include <QUrl>

namespace flipx::detail {

LibraryEntry makeLibraryEntry(const DocumentRecord& record, const ReadingHistoryRepository* history)
{
    LibraryEntry entry;
    entry.record = record;
    if (history && record.id >= 0) {
        if (const auto progress = history->progress(record.id))
            entry.currentPage = qMax(0, progress->currentPage);
    }
    const QFileInfo file(record.filePath);
    entry.fileExists = !record.filePath.isEmpty() && file.exists() && file.isFile();
    entry.coverExists = !record.coverPath.isEmpty() && QFileInfo(record.coverPath).isFile();
    return entry;
}

QHash<int, QByteArray> libraryRoleNames()
{
    using R = LibraryManager::Roles;
    return {
        {R::LibraryIdRole, "libraryId"},
        {R::FilePathRole, "filePath"},
        {R::FileNameRole, "fileName"},
        {R::TitleRole, "title"},
        {R::AuthorRole, "author"},
        {R::PageCountRole, "pageCount"},
        {R::FileSizeRole, "fileSize"},
        {R::FileSizeTextRole, "fileSizeText"},
        {R::DateAddedRole, "dateAdded"},
        {R::LastOpenedRole, "lastOpened"},
        {R::LastOpenedTextRole, "lastOpenedText"},
        {R::CoverUrlRole, "coverUrl"},
        {R::CurrentPageRole, "currentPage"},
        {R::ProgressRole, "progress"},
        {R::FileExistsRole, "fileExists"},
    };
}

qreal readingProgress(const LibraryEntry& entry)
{
    const int pages = entry.record.pageCount;
    if (pages <= 0)
        return 0.0;
    if (!entry.record.lastOpened.isValid() && entry.currentPage == 0)
        return 0.0;
    const qreal value = qreal(entry.currentPage + 1) / qreal(pages);
    return qBound<qreal>(0.0, value, 1.0);
}

QVariant libraryRoleData(const LibraryEntry& entry, int role)
{
    using R = LibraryManager::Roles;
    const DocumentRecord& r = entry.record;
    switch (role) {
    case R::LibraryIdRole: return r.id;
    case R::FilePathRole: return r.filePath;
    case R::FileNameRole: return QFileInfo(r.filePath).fileName();
    case Qt::DisplayRole:
    case R::TitleRole: return r.title;
    case R::AuthorRole: return r.author;
    case R::PageCountRole: return r.pageCount;
    case R::FileSizeRole: return r.fileSize;
    case R::FileSizeTextRole: return LibraryManager::formatFileSize(r.fileSize);
    case R::DateAddedRole: return r.dateAdded.toLocalTime();
    case R::LastOpenedRole: return r.lastOpened.isValid() ? r.lastOpened.toLocalTime() : QDateTime();
    case R::LastOpenedTextRole: return LibraryManager::formatRelativeDate(r.lastOpened);
    case R::CoverUrlRole:
        // A string (not a QUrl) so QML can compare it with "" directly.
        return entry.coverExists ? QUrl::fromLocalFile(r.coverPath).toString() : QString();
    case R::CurrentPageRole: return entry.currentPage;
    case R::ProgressRole: return readingProgress(entry);
    case R::FileExistsRole: return entry.fileExists;
    default: return {};
    }
}

QVariantMap libraryEntryMap(const LibraryEntry& entry)
{
    QVariantMap map;
    const QHash<int, QByteArray> names = libraryRoleNames();
    for (auto it = names.cbegin(); it != names.cend(); ++it)
        map.insert(QString::fromLatin1(it.value()), libraryRoleData(entry, it.key()));
    return map;
}

bool deleteCoverFile(const QString& coverPath)
{
    if (coverPath.isEmpty())
        return false;
    const QFileInfo cover(coverPath);
    if (!cover.exists())
        return false;
    if (!cover.isFile() || cover.isSymLink()) {
        qCWarning(lcLibrary) << "Not deleting cover" << coverPath << "- not a regular file";
        return false;
    }
    if (cover.suffix().compare(QLatin1String("png"), Qt::CaseInsensitive) != 0) {
        qCWarning(lcLibrary) << "Not deleting cover" << coverPath << "- not a PNG file";
        return false;
    }
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    constexpr Qt::CaseSensitivity pathCase = Qt::CaseInsensitive;
#else
    constexpr Qt::CaseSensitivity pathCase = Qt::CaseSensitive;
#endif
    const QString coversCanonical = QFileInfo(AppPaths::coversDir()).canonicalFilePath();
    const QString parentCanonical = QFileInfo(cover.absolutePath()).canonicalFilePath();
    if (coversCanonical.isEmpty() || parentCanonical.compare(coversCanonical, pathCase) != 0) {
        qCWarning(lcLibrary) << "Not deleting cover" << coverPath << "- outside the covers directory";
        return false;
    }
    if (!QFile::remove(cover.absoluteFilePath())) {
        qCWarning(lcLibrary) << "Could not delete cover" << coverPath;
        return false;
    }
    return true;
}

bool sameEntry(const LibraryEntry& a, const LibraryEntry& b)
{
    const DocumentRecord& x = a.record;
    const DocumentRecord& y = b.record;
    return x.id == y.id && x.filePath == y.filePath && x.title == y.title && x.author == y.author
        && x.pageCount == y.pageCount && x.fileSize == y.fileSize && x.dateAdded == y.dateAdded
        && x.lastOpened == y.lastOpened && x.coverPath == y.coverPath && x.fingerprint == y.fingerprint
        && a.currentPage == b.currentPage && a.fileExists == b.fileExists && a.coverExists == b.coverExists;
}

} // namespace flipx::detail
