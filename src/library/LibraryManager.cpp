#include "LibraryManager.h"

#include "BookMetadata.h"

#include "core/AppPaths.h"
#include "core/Logger.h"
#include "pdf/IPdfDocument.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QSet>

namespace flipx {

namespace {

std::optional<LibrarySort> sortFromString(const QString& mode)
{
    if (mode == QLatin1String("recent"))
        return LibrarySort::Recent;
    if (mode == QLatin1String("title"))
        return LibrarySort::Title;
    if (mode == QLatin1String("author"))
        return LibrarySort::Author;
    if (mode == QLatin1String("added"))
        return LibrarySort::Added;
    return std::nullopt;
}

} // namespace

// ---------------------------------------------------------------------------
// LibraryManager
// ---------------------------------------------------------------------------

LibraryManager::LibraryManager(LibraryRepository* library, ReadingHistoryRepository* history, QObject* parent)
    : QAbstractListModel(parent), m_library(library), m_history(history)
{
    refresh();
}

void LibraryManager::setSearchText(const QString& text)
{
    if (text == m_searchText)
        return;
    m_searchText = text;
    emit searchTextChanged();
    refresh();
}

void LibraryManager::setSortMode(const QString& mode)
{
    if (mode == m_sortMode)
        return;
    if (!sortFromString(mode)) {
        qCWarning(lcLibrary) << "Ignoring unknown library sort mode" << mode;
        return;
    }
    m_sortMode = mode;
    emit sortModeChanged();
    refresh();
}

int LibraryManager::totalCount() const
{
    return m_library ? qMax(0, m_library->count()) : 0;
}

LibrarySort LibraryManager::currentSort() const
{
    return sortFromString(m_sortMode).value_or(LibrarySort::Recent);
}

LibraryManager::Row LibraryManager::makeRow(const DocumentRecord& record) const
{
    return detail::makeLibraryEntry(record, m_history);
}

void LibraryManager::refresh()
{
    QList<Row> rows;
    if (m_library) {
        const QList<DocumentRecord> records = m_library->list(currentSort(), m_searchText.trimmed());
        rows.reserve(records.size());
        for (const DocumentRecord& record : records)
            rows.append(makeRow(record));
    }
    applyRows(std::move(rows));
}

void LibraryManager::applyRows(QList<Row> rows)
{
    QSet<qint64> oldIds;
    QSet<qint64> newIds;
    for (const Row& r : std::as_const(m_rows))
        oldIds.insert(r.record.id);
    for (const Row& r : std::as_const(rows))
        newIds.insert(r.record.id);

    QList<qint64> oldSurvivors;
    QList<qint64> newSurvivors;
    for (const Row& r : std::as_const(m_rows)) {
        if (newIds.contains(r.record.id))
            oldSurvivors.append(r.record.id);
    }
    for (const Row& r : std::as_const(rows)) {
        if (oldIds.contains(r.record.id))
            newSurvivors.append(r.record.id);
    }

    const bool duplicates = oldIds.size() != m_rows.size() || newIds.size() != rows.size();
    if (duplicates || oldSurvivors != newSurvivors) {
        // Entries were reordered (sort change, a book moved to the top of
        // "recent"): fine-grained moves are not worth it for a grid.
        beginResetModel();
        m_rows = std::move(rows);
        endResetModel();
        emit countChanged();
        return;
    }

    // 1. Remove the entries that disappeared (contiguous runs, back to front).
    for (qsizetype i = m_rows.size() - 1; i >= 0;) {
        if (newIds.contains(m_rows.at(i).record.id)) {
            --i;
            continue;
        }
        qsizetype start = i;
        while (start > 0 && !newIds.contains(m_rows.at(start - 1).record.id))
            --start;
        beginRemoveRows({}, int(start), int(i));
        m_rows.remove(start, i - start + 1);
        endRemoveRows();
        i = start - 1;
    }

    // 2. m_rows now holds the survivors in the same order as in `rows`:
    //    insert new runs and refresh changed survivors.
    for (qsizetype i = 0; i < rows.size();) {
        if (i < m_rows.size() && m_rows.at(i).record.id == rows.at(i).record.id) {
            if (!detail::sameEntry(m_rows.at(i), rows.at(i))) {
                m_rows[i] = rows.at(i);
                const QModelIndex idx = index(int(i));
                emit dataChanged(idx, idx);
            }
            ++i;
            continue;
        }
        qsizetype end = i;
        while (end + 1 < rows.size() && !oldIds.contains(rows.at(end + 1).record.id))
            ++end;
        beginInsertRows({}, int(i), int(end));
        for (qsizetype k = i; k <= end; ++k)
            m_rows.insert(k, rows.at(k));
        endInsertRows();
        i = end + 1;
    }

    emit countChanged();
}

void LibraryManager::refreshEntry(qint64 libraryId)
{
    if (!m_library)
        return;
    const int row = rowOf(libraryId);
    const std::optional<DocumentRecord> record = m_library->findById(libraryId);

    if (row < 0) {
        // New entry (just imported) or one hidden by the filter: a full
        // re-query places it correctly (emits an insert, not a reset).
        if (record)
            refresh();
        return;
    }
    if (!record) {
        beginRemoveRows({}, row, row);
        m_rows.removeAt(row);
        endRemoveRows();
        emit countChanged();
        return;
    }
    Row updated = makeRow(*record);
    if (!detail::sameEntry(m_rows.at(row), updated)) {
        m_rows[row] = std::move(updated);
        const QModelIndex idx = index(row);
        emit dataChanged(idx, idx);
    }
}

bool LibraryManager::remove(qint64 libraryId)
{
    if (!m_library)
        return false;
    const std::optional<DocumentRecord> record = m_library->findById(libraryId);
    if (!record) {
        qCWarning(lcLibrary) << "remove: no library entry with id" << libraryId;
        return false;
    }
    if (!m_library->remove(libraryId)) {
        qCWarning(lcLibrary) << "remove: database removal failed for id" << libraryId;
        return false;
    }

    // The PDF itself is never touched; only our own cover image goes away,
    // and only if no other entry still uses it.
    bool coverShared = false;
    if (!record->fingerprint.isEmpty()) {
        if (const auto other = m_library->findByFingerprint(record->fingerprint))
            coverShared = other->coverPath == record->coverPath;
    }
    if (!coverShared)
        detail::deleteCoverFile(record->coverPath);

    const int row = rowOf(libraryId);
    if (row >= 0) {
        beginRemoveRows({}, row, row);
        m_rows.removeAt(row);
        endRemoveRows();
    }
    emit countChanged();
    emit entryRemoved(libraryId);
    qCInfo(lcLibrary) << "Removed library entry" << libraryId << record->filePath;
    return true;
}

QString LibraryManager::locate(qint64 libraryId, const QUrl& newFile)
{
    if (!m_library)
        return tr("The library is not available.");
    std::optional<DocumentRecord> record = m_library->findById(libraryId);
    if (!record)
        return tr("This book is no longer in the library.");

    QString path;
    if (newFile.isLocalFile())
        path = newFile.toLocalFile();
    else if (newFile.scheme().isEmpty())
        path = newFile.toString();
    if (path.isEmpty())
        return tr("Only local files can be used.");

    const QFileInfo info(path);
    if (!info.exists())
        return tr("The file “%1” does not exist.").arg(info.fileName());
    if (!info.isFile())
        return tr("“%1” is not a file.").arg(info.fileName());
    if (!info.isReadable())
        return tr("The file “%1” cannot be read.").arg(info.fileName());
    if (!PdfDocumentFactory::looksLikePdf(info.absoluteFilePath()))
        return tr("“%1” is not a PDF document.").arg(info.fileName());

    const QString cleanPath = QDir::cleanPath(info.absoluteFilePath());
    if (const auto existing = m_library->findByPath(cleanPath); existing && existing->id != libraryId)
        return tr("This file is already in your library as “%1”.").arg(existing->title);

    if (!m_library->updatePath(libraryId, cleanPath))
        return tr("The library could not be updated.");

    // Keep size and fingerprint in sync with the new file so a later import
    // of the same content is recognised.
    record->filePath = cleanPath;
    record->fileSize = info.size();
    const QString fingerprint = fingerprintFile(cleanPath);
    if (!fingerprint.isEmpty())
        record->fingerprint = fingerprint;
    if (m_library->upsert(*record) < 0)
        qCWarning(lcLibrary) << "locate: could not update size/fingerprint for" << libraryId;

    qCInfo(lcLibrary) << "Relinked library entry" << libraryId << "to" << cleanPath;
    refresh();
    return {};
}

QVariantMap LibraryManager::get(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return {};
    return detail::libraryEntryMap(m_rows.at(row));
}

int LibraryManager::rowOf(qint64 libraryId) const
{
    for (qsizetype i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).record.id == libraryId)
            return int(i);
    }
    return -1;
}

QString LibraryManager::formatFileSize(qint64 bytes)
{
    if (bytes <= 0)
        return QStringLiteral("0 KB");
    constexpr double kKiB = 1024.0;
    constexpr double kMiB = kKiB * 1024.0;
    constexpr double kGiB = kMiB * 1024.0;
    const double b = double(bytes);
    if (bytes < 1024)
        return bytes == 1 ? QStringLiteral("1 byte") : QStringLiteral("%1 bytes").arg(bytes);
    if (b < kMiB) {
        const qint64 kb = qMax<qint64>(1, qRound64(b / kKiB));
        if (kb < 1024)
            return QStringLiteral("%1 KB").arg(kb);
        return QStringLiteral("1.0 MB");
    }
    if (b < kGiB) {
        const double mb = b / kMiB;
        if (mb >= 1023.95)
            return QStringLiteral("1.0 GB");
        return QStringLiteral("%1 MB").arg(mb, 0, 'f', 1);
    }
    return QStringLiteral("%1 GB").arg(b / kGiB, 0, 'f', 1);
}

QString LibraryManager::formatRelativeDate(const QDateTime& when)
{
    if (!when.isValid())
        return tr("Never");
    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime local = when.toLocalTime();
    const qint64 seconds = local.secsTo(now);
    if (seconds >= -60 && seconds < 60)
        return tr("Just now");

    const qint64 days = local.date().daysTo(now.date());
    if (days == 0)
        return tr("Today");
    if (days == 1)
        return tr("Yesterday");
    if (days > 1 && days < 7)
        return tr("%1 days ago").arg(days);
    return QLocale().toString(local.date(), QLocale::ShortFormat);
}

int LibraryManager::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant LibraryManager::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    return detail::libraryRoleData(m_rows.at(index.row()), role);
}

QHash<int, QByteArray> LibraryManager::roleNames() const
{
    return detail::libraryRoleNames();
}

} // namespace flipx
