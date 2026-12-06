#pragma once

// Private helpers shared by LibraryManager and RecentBooksManager so both
// models expose exactly the same roles with the same value formatting.

#include "storage/Repositories.h"

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QVariant>
#include <QVariantMap>

namespace flipx::detail {

struct LibraryEntry {
    DocumentRecord record;
    int currentPage = 0;
    bool fileExists = true;
    bool coverExists = false;
};

// Loads progress and checks the file system (file + cover) for one record.
LibraryEntry makeLibraryEntry(const DocumentRecord& record, const ReadingHistoryRepository* history);

QHash<int, QByteArray> libraryRoleNames();
QVariant libraryRoleData(const LibraryEntry& entry, int role);
QVariantMap libraryEntryMap(const LibraryEntry& entry);

// True if every user-visible field of the two entries is equal.
bool sameEntry(const LibraryEntry& a, const LibraryEntry& b);

// Reading progress in 0..1: the share of pages reached, 0 if never opened.
qreal readingProgress(const LibraryEntry& entry);

// Deletes a cover image, but only if it is a regular PNG file located
// directly inside AppPaths::coversDir(). Anything else is left untouched (the
// path comes from the database, which must never be able to make FlipX
// delete arbitrary files). Returns true if a file was removed.
bool deleteCoverFile(const QString& coverPath);

} // namespace flipx::detail
