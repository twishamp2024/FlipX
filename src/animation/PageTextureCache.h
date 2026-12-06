#pragma once

#include <QHash>
#include <QImage>
#include <QSet>

#include <cstdint>
#include <list>

namespace flipx {

struct PageImageKey {
    quint64 documentId = 0;
    int page = -1;
    int rotation = 0;
    int width = 0; // pixel width of the rendered image

    friend bool operator==(const PageImageKey& a, const PageImageKey& b)
    {
        return a.documentId == b.documentId && a.page == b.page && a.rotation == b.rotation && a.width == b.width;
    }
};
size_t qHash(const PageImageKey& key, size_t seed = 0) noexcept;

// LRU cache of rendered page images (CPU side) with a byte budget.
//
// The GPU side is handled by PageCurlItem, which keeps one QSGTexture per
// distinct image (keyed by QImage::cacheKey) and therefore only uploads an
// image the first time it is shown.
//
// Pinned pages (the visible spread and the pages needed for the next turn)
// are never evicted, even when over budget; eviction resumes once they are
// unpinned. Not thread-safe: GUI thread only.
class PageTextureCache {
public:
    explicit PageTextureCache(qint64 byteLimit = 384ll * 1024 * 1024);

    void setByteLimit(qint64 bytes); // trims immediately
    qint64 byteLimit() const { return m_limit; }
    qint64 bytes() const { return m_bytes; }
    int count() const { return int(m_map.size()); }

    void insert(const PageImageKey& key, const QImage& image);
    // Exact lookup; marks the entry most-recently-used. Null image if absent.
    QImage find(const PageImageKey& key);
    bool contains(const PageImageKey& key) const;
    // Best available image of a page for a desired width: the exact width if
    // cached, otherwise the smallest image wider than desired, otherwise the
    // widest smaller one. Null if the page has no cached image.
    QImage best(quint64 documentId, int page, int rotation, int desiredWidth);

    // Pin set: (documentId, page) pairs protected from eviction.
    void setPinned(quint64 documentId, const QSet<int>& pages);
    void removeDocument(quint64 documentId);
    void clear();

    // Statistics for the performance settings page.
    quint64 hits() const { return m_hits; }
    quint64 misses() const { return m_misses; }

private:
    struct Entry {
        PageImageKey key;
        QImage image;
        qint64 bytes = 0;
    };
    void trim();
    bool isPinned(const PageImageKey& key) const;

    qint64 m_limit;
    qint64 m_bytes = 0;
    std::list<Entry> m_lru; // front = most recently used
    QHash<PageImageKey, std::list<Entry>::iterator> m_map;
    quint64 m_pinnedDocument = 0;
    QSet<int> m_pinned;
    quint64 m_hits = 0;
    quint64 m_misses = 0;
};

} // namespace flipx
