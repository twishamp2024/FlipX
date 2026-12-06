#include "animation/PageTextureCache.h"

#include "core/Logger.h"

#include <QHashFunctions>

#include <algorithm>

namespace flipx {

size_t qHash(const PageImageKey& key, size_t seed) noexcept
{
    return qHashMulti(seed, key.documentId, key.page, key.rotation, key.width);
}

PageTextureCache::PageTextureCache(qint64 byteLimit)
    : m_limit(std::max<qint64>(byteLimit, 0))
{
}

void PageTextureCache::setByteLimit(qint64 bytes)
{
    m_limit = std::max<qint64>(bytes, 0);
    trim();
}

void PageTextureCache::insert(const PageImageKey& key, const QImage& image)
{
    if (image.isNull()) {
        // A null image carries no information; never let it shadow a real one.
        return;
    }
    const qint64 size = std::max<qint64>(image.sizeInBytes(), 1);

    auto it = m_map.find(key);
    if (it != m_map.end()) {
        // Replace in place and move to the front.
        auto node = it.value();
        m_bytes -= node->bytes;
        node->image = image;
        node->bytes = size;
        m_bytes += size;
        m_lru.splice(m_lru.begin(), m_lru, node);
    } else {
        m_lru.push_front(Entry{key, image, size});
        m_map.insert(key, m_lru.begin());
        m_bytes += size;
    }
    trim();
}

QImage PageTextureCache::find(const PageImageKey& key)
{
    auto it = m_map.find(key);
    if (it == m_map.end()) {
        ++m_misses;
        return {};
    }
    ++m_hits;
    auto node = it.value();
    m_lru.splice(m_lru.begin(), m_lru, node);
    return node->image;
}

bool PageTextureCache::contains(const PageImageKey& key) const
{
    return m_map.contains(key);
}

QImage PageTextureCache::best(quint64 documentId, int page, int rotation, int desiredWidth)
{
    // Candidates are the cached widths of this page. The cache holds at most a
    // few hundred entries, so a linear scan is cheaper than a secondary index
    // that would have to be kept consistent on every insert and eviction.
    std::list<Entry>::iterator exact = m_lru.end();
    std::list<Entry>::iterator larger = m_lru.end();  // smallest image wider than desired
    std::list<Entry>::iterator smaller = m_lru.end(); // widest image narrower than desired
    for (auto it = m_lru.begin(); it != m_lru.end(); ++it) {
        const PageImageKey& k = it->key;
        if (k.documentId != documentId || k.page != page || k.rotation != rotation)
            continue;
        if (k.width == desiredWidth) {
            exact = it;
            break;
        }
        if (k.width > desiredWidth) {
            if (larger == m_lru.end() || k.width < larger->key.width)
                larger = it;
        } else if (smaller == m_lru.end() || k.width > smaller->key.width) {
            smaller = it;
        }
    }
    auto chosen = exact != m_lru.end() ? exact : (larger != m_lru.end() ? larger : smaller);
    if (chosen == m_lru.end()) {
        ++m_misses;
        return {};
    }
    ++m_hits;
    m_lru.splice(m_lru.begin(), m_lru, chosen);
    return chosen->image;
}

void PageTextureCache::setPinned(quint64 documentId, const QSet<int>& pages)
{
    m_pinnedDocument = documentId;
    m_pinned = pages;
    // Pages that just lost their pin may now be evictable.
    trim();
}

void PageTextureCache::removeDocument(quint64 documentId)
{
    for (auto it = m_lru.begin(); it != m_lru.end();) {
        if (it->key.documentId == documentId) {
            m_bytes -= it->bytes;
            m_map.remove(it->key);
            it = m_lru.erase(it);
        } else {
            ++it;
        }
    }
    if (m_pinnedDocument == documentId) {
        m_pinnedDocument = 0;
        m_pinned.clear();
    }
}

void PageTextureCache::clear()
{
    m_lru.clear();
    m_map.clear();
    m_bytes = 0;
}

bool PageTextureCache::isPinned(const PageImageKey& key) const
{
    return key.documentId == m_pinnedDocument && m_pinned.contains(key.page);
}

void PageTextureCache::trim()
{
    if (m_bytes <= m_limit)
        return;
    // Walk from the least recently used end; pinned entries are skipped and
    // stay put. Stops as soon as the budget is met.
    auto it = m_lru.end();
    while (m_bytes > m_limit && it != m_lru.begin()) {
        --it;
        if (isPinned(it->key))
            continue;
        m_bytes -= it->bytes;
        m_map.remove(it->key);
        it = m_lru.erase(it); // returns the element after; the loop steps back again
    }
    if (m_bytes > m_limit)
        qCDebug(lcRender) << "page cache over budget with pinned pages:" << m_bytes << "of" << m_limit << "bytes";
}

} // namespace flipx
