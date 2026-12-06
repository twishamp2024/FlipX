#include "ReaderModels.h"

#include "core/Logger.h"

#include <algorithm>

namespace flipx {

BookmarkModel::BookmarkModel(BookmarkRepository* repository, QObject* parent)
    : QAbstractListModel(parent), m_repo(repository)
{
}

void BookmarkModel::setDocument(qint64 documentId)
{
    m_documentId = documentId < 0 ? -1 : documentId;
    reload(); // always re-read: the same document may have been reopened
}

void BookmarkModel::reload()
{
    const int oldCount = int(m_items.size());
    beginResetModel();
    m_items.clear();
    if (m_repo && m_documentId >= 0)
        m_items = m_repo->forDocument(m_documentId);
    endResetModel();
    if (oldCount != m_items.size())
        emit countChanged();
    emit bookmarksChanged();
}

qint64 BookmarkModel::add(int page, const QString& title)
{
    if (!m_repo || m_documentId < 0 || page < 0)
        return -1;
    const qint64 id = m_repo->add(m_documentId, page, title);
    if (id < 0) {
        qCWarning(lcReader) << "Could not add a bookmark for page" << page + 1;
        return -1;
    }
    reload();
    return id;
}

bool BookmarkModel::remove(qint64 bookmarkId)
{
    if (!m_repo || m_documentId < 0)
        return false;
    const bool known = std::any_of(m_items.cbegin(), m_items.cend(),
                                   [bookmarkId](const Bookmark& b) { return b.id == bookmarkId; });
    if (!known)
        return false;
    if (!m_repo->remove(bookmarkId))
        return false;
    reload();
    return true;
}

bool BookmarkModel::removeForPage(int page)
{
    if (!m_repo || m_documentId < 0)
        return false;
    bool removed = false;
    for (const Bookmark& b : std::as_const(m_items)) {
        if (b.pageNumber == page && m_repo->remove(b.id))
            removed = true;
    }
    if (removed)
        reload();
    return removed;
}

bool BookmarkModel::rename(qint64 bookmarkId, const QString& title)
{
    if (!m_repo || m_documentId < 0)
        return false;
    for (int row = 0; row < m_items.size(); ++row) {
        if (m_items.at(row).id != bookmarkId)
            continue;
        const QString clean = title.simplified();
        if (!m_repo->rename(bookmarkId, clean))
            return false;
        m_items[row].title = clean;
        const QModelIndex idx = index(row);
        emit dataChanged(idx, idx, {TitleRole});
        emit bookmarksChanged();
        return true;
    }
    return false;
}

bool BookmarkModel::hasBookmark(int page) const
{
    return std::any_of(m_items.cbegin(), m_items.cend(), [page](const Bookmark& b) { return b.pageNumber == page; });
}

int BookmarkModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_items.size());
}

QVariant BookmarkModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const Bookmark& b = m_items.at(index.row());
    switch (role) {
    case IdRole: return b.id;
    case PageRole: return b.pageNumber;
    case Qt::DisplayRole:
    case TitleRole: return b.title;
    case CreatedRole: return b.createdAt;
    default: return {};
    }
}

QHash<int, QByteArray> BookmarkModel::roleNames() const
{
    return {
        {IdRole, "bookmarkId"},
        {PageRole, "page"},
        {TitleRole, "title"},
        {CreatedRole, "createdAt"},
    };
}

} // namespace flipx
