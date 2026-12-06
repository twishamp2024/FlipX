#pragma once

#include "pdf/PdfTypes.h"
#include "storage/Repositories.h"

#include <QAbstractListModel>
#include <QList>

namespace flipx {

// Flattened, collapsible table of contents for a QML ListView.
// Roles: title, page (0-based, -1 = none), level (depth), hasChildren, expanded.
class OutlineModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(bool empty READ isEmpty NOTIFY countChanged)
public:
    enum Roles { TitleRole = Qt::UserRole + 1, PageRole, LevelRole, HasChildrenRole, ExpandedRole };

    explicit OutlineModel(QObject* parent = nullptr);
    void setOutline(std::vector<PdfOutlineItem> items); // top level expanded, deeper collapsed
    void clear();
    bool isEmpty() const { return m_visible.isEmpty(); }
    // Title of the outline entry whose section contains `page` (the entry
    // with the greatest start page <= page; deepest wins ties), or "".
    QString titleForPage(int page) const;

    Q_INVOKABLE void toggle(int row);
    Q_INVOKABLE void expandAll();
    Q_INVOKABLE void collapseAll();

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void countChanged();

private:
    struct Node {
        QString title;
        int page = -1;
        int level = 0;
        int parent = -1;
        bool hasChildren = false;
        bool expanded = false;
    };
    void rebuildVisible();
    QList<Node> m_nodes;   // pre-order
    QList<int> m_visible;  // indices into m_nodes
};

// Search results. Roles: page (0-based), context, charIndex, charCount, rects (QVariantList of QRectF, normalized).
class SearchResultsModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    enum Roles { PageRole = Qt::UserRole + 1, ContextRole, CharIndexRole, CharCountRole, RectsRole };

    explicit SearchResultsModel(QObject* parent = nullptr);
    void clear();
    void append(const QList<PdfSearchHit>& hits); // keeps rows sorted by (page, charIndex)
    const PdfSearchHit& hit(int row) const { return m_hits.at(row); }
    // Normalized rects of all hits on `page` (for highlights).
    QList<QRectF> rectsForPage(int page) const;
    // Row of the first hit at or after `page`, wrapping; -1 if empty.
    int firstRowFromPage(int page) const;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void countChanged();

private:
    QList<PdfSearchHit> m_hits;
};

// Bookmarks of the open document, backed by BookmarkRepository.
// Roles: bookmarkId, page (0-based), title, createdAt.
class BookmarkModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    enum Roles { IdRole = Qt::UserRole + 1, PageRole, TitleRole, CreatedRole };

    BookmarkModel(BookmarkRepository* repository, QObject* parent = nullptr);
    void setDocument(qint64 documentId); // -1 = none (model becomes empty)
    qint64 documentId() const { return m_documentId; }

    qint64 add(int page, const QString& title);
    bool remove(qint64 bookmarkId);
    bool removeForPage(int page);
    bool rename(qint64 bookmarkId, const QString& title);
    bool hasBookmark(int page) const;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void countChanged();
    void bookmarksChanged();

private:
    void reload();
    BookmarkRepository* m_repo;
    qint64 m_documentId = -1;
    QList<Bookmark> m_items;
};

} // namespace flipx
