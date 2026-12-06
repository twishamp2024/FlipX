#include "ReaderModels.h"

namespace flipx {

namespace {
// Guards against pathological outlines (deep recursion / huge trees).
constexpr int kMaxDepth = 64;
constexpr int kMaxNodes = 100000;
} // namespace

OutlineModel::OutlineModel(QObject* parent) : QAbstractListModel(parent) {}

void OutlineModel::setOutline(std::vector<PdfOutlineItem> items)
{
    beginResetModel();
    m_nodes.clear();
    m_visible.clear();

    // Iterative pre-order flattening (no recursion on untrusted input).
    struct Frame {
        const std::vector<PdfOutlineItem>* list;
        std::size_t index;
        int parent;
        int level;
    };
    std::vector<Frame> stack;
    stack.push_back({&items, 0, -1, 0});
    while (!stack.empty() && m_nodes.size() < kMaxNodes) {
        Frame& f = stack.back();
        if (f.index >= f.list->size()) {
            stack.pop_back();
            continue;
        }
        const PdfOutlineItem& item = (*f.list)[f.index++];
        Node node;
        node.title = item.title.simplified();
        node.page = item.page;
        node.level = f.level;
        node.parent = f.parent;
        node.hasChildren = !item.children.empty() && f.level + 1 < kMaxDepth;
        node.expanded = f.level == 0;
        const int nodeIndex = int(m_nodes.size());
        m_nodes.append(node);
        if (node.hasChildren)
            stack.push_back({&item.children, 0, nodeIndex, f.level + 1});
    }

    rebuildVisible();
    endResetModel();
    emit countChanged();
}

void OutlineModel::clear()
{
    if (m_nodes.isEmpty())
        return;
    beginResetModel();
    m_nodes.clear();
    m_visible.clear();
    endResetModel();
    emit countChanged();
}

QString OutlineModel::titleForPage(int page) const
{
    if (page < 0)
        return {};
    int bestPage = -1;
    QString best;
    for (const Node& n : m_nodes) {
        // ">=" so that, for equal start pages, the later (deeper) entry wins.
        if (n.page >= 0 && n.page <= page && n.page >= bestPage && !n.title.isEmpty()) {
            bestPage = n.page;
            best = n.title;
        }
    }
    return best;
}

void OutlineModel::rebuildVisible()
{
    m_visible.clear();
    // A node is visible when every ancestor is expanded. Pre-order lets us
    // skip collapsed subtrees by level.
    int skipDeeperThan = -1;
    for (int i = 0; i < m_nodes.size(); ++i) {
        const Node& n = m_nodes.at(i);
        if (skipDeeperThan >= 0) {
            if (n.level > skipDeeperThan)
                continue;
            skipDeeperThan = -1;
        }
        m_visible.append(i);
        if (n.hasChildren && !n.expanded)
            skipDeeperThan = n.level;
    }
}

void OutlineModel::toggle(int row)
{
    if (row < 0 || row >= m_visible.size())
        return;
    const int nodeIndex = m_visible.at(row);
    Node& node = m_nodes[nodeIndex];
    if (!node.hasChildren)
        return;

    if (node.expanded) {
        // Count the visible rows that belong to this subtree.
        int last = row;
        while (last + 1 < m_visible.size() && m_nodes.at(m_visible.at(last + 1)).level > node.level)
            ++last;
        node.expanded = false;
        if (last > row) {
            beginRemoveRows({}, row + 1, last);
            m_visible.remove(row + 1, last - row);
            endRemoveRows();
        }
    } else {
        node.expanded = true;
        // Collect the descendants that become visible.
        QList<int> added;
        int skipDeeperThan = -1;
        for (int i = nodeIndex + 1; i < m_nodes.size() && m_nodes.at(i).level > node.level; ++i) {
            const Node& n = m_nodes.at(i);
            if (skipDeeperThan >= 0) {
                if (n.level > skipDeeperThan)
                    continue;
                skipDeeperThan = -1;
            }
            added.append(i);
            if (n.hasChildren && !n.expanded)
                skipDeeperThan = n.level;
        }
        if (!added.isEmpty()) {
            beginInsertRows({}, row + 1, row + int(added.size()));
            for (int k = 0; k < added.size(); ++k)
                m_visible.insert(row + 1 + k, added.at(k));
            endInsertRows();
        }
    }
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {ExpandedRole});
    emit countChanged();
}

void OutlineModel::expandAll()
{
    beginResetModel();
    for (Node& n : m_nodes)
        n.expanded = n.hasChildren;
    rebuildVisible();
    endResetModel();
    emit countChanged();
}

void OutlineModel::collapseAll()
{
    beginResetModel();
    for (Node& n : m_nodes)
        n.expanded = false;
    rebuildVisible();
    endResetModel();
    emit countChanged();
}

int OutlineModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_visible.size());
}

QVariant OutlineModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visible.size())
        return {};
    const Node& n = m_nodes.at(m_visible.at(index.row()));
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole: return n.title;
    case PageRole: return n.page;
    case LevelRole: return n.level;
    case HasChildrenRole: return n.hasChildren;
    case ExpandedRole: return n.expanded;
    default: return {};
    }
}

QHash<int, QByteArray> OutlineModel::roleNames() const
{
    return {
        {TitleRole, "title"},
        {PageRole, "page"},
        {LevelRole, "level"},
        {HasChildrenRole, "hasChildren"},
        {ExpandedRole, "expanded"},
    };
}

} // namespace flipx
