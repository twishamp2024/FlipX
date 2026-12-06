#include "ReaderModels.h"

#include <algorithm>

namespace flipx {

namespace {

bool hitLess(const PdfSearchHit& a, const PdfSearchHit& b)
{
    return a.page != b.page ? a.page < b.page : a.charIndex < b.charIndex;
}

QVariantList rectsToVariant(const QList<QRectF>& rects)
{
    QVariantList out;
    out.reserve(rects.size());
    for (const QRectF& r : rects)
        out.append(QVariant::fromValue(r));
    return out;
}

} // namespace

SearchResultsModel::SearchResultsModel(QObject* parent) : QAbstractListModel(parent) {}

void SearchResultsModel::clear()
{
    if (m_hits.isEmpty())
        return;
    beginResetModel();
    m_hits.clear();
    endResetModel();
    emit countChanged();
}

void SearchResultsModel::append(const QList<PdfSearchHit>& hits)
{
    if (hits.isEmpty())
        return;
    QList<PdfSearchHit> batch = hits;
    std::stable_sort(batch.begin(), batch.end(), hitLess);

    // Fast path: the whole (sorted) batch fits between two existing rows,
    // which is always the case for the engine's one-batch-per-page stream.
    const auto pos = std::upper_bound(m_hits.begin(), m_hits.end(), batch.front(), hitLess);
    const bool fits = pos == m_hits.end() || !hitLess(*pos, batch.back());
    if (fits) {
        const int row = int(pos - m_hits.begin());
        beginInsertRows({}, row, row + int(batch.size()) - 1);
        // Insert in reverse at a fixed index keeps the batch order.
        for (auto it = batch.crbegin(); it != batch.crend(); ++it)
            m_hits.insert(row, *it);
        endInsertRows();
    } else {
        for (const PdfSearchHit& h : batch) {
            const auto p = std::upper_bound(m_hits.begin(), m_hits.end(), h, hitLess);
            const int row = int(p - m_hits.begin());
            beginInsertRows({}, row, row);
            m_hits.insert(row, h);
            endInsertRows();
        }
    }
    emit countChanged();
}

QList<QRectF> SearchResultsModel::rectsForPage(int page) const
{
    QList<QRectF> out;
    PdfSearchHit probe;
    probe.page = page;
    probe.charIndex = -1;
    auto it = std::lower_bound(m_hits.cbegin(), m_hits.cend(), probe, hitLess);
    for (; it != m_hits.cend() && it->page == page; ++it)
        out.append(it->rects);
    return out;
}

int SearchResultsModel::firstRowFromPage(int page) const
{
    if (m_hits.isEmpty())
        return -1;
    PdfSearchHit probe;
    probe.page = page;
    probe.charIndex = -1;
    const auto it = std::lower_bound(m_hits.cbegin(), m_hits.cend(), probe, hitLess);
    if (it == m_hits.cend())
        return 0; // wrap around to the first hit of the document
    return int(it - m_hits.cbegin());
}

int SearchResultsModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_hits.size());
}

QVariant SearchResultsModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_hits.size())
        return {};
    const PdfSearchHit& h = m_hits.at(index.row());
    switch (role) {
    case PageRole: return h.page;
    case Qt::DisplayRole:
    case ContextRole: return h.context;
    case CharIndexRole: return h.charIndex;
    case CharCountRole: return h.charCount;
    case RectsRole: return rectsToVariant(h.rects);
    default: return {};
    }
}

QHash<int, QByteArray> SearchResultsModel::roleNames() const
{
    return {
        {PageRole, "page"},
        {ContextRole, "context"},
        {CharIndexRole, "charIndex"},
        {CharCountRole, "charCount"},
        {RectsRole, "rects"},
    };
}

} // namespace flipx
