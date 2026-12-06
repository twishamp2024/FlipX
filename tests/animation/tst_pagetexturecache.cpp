// PageTextureCache: LRU with byte budget, pinning, best().
#include "animation/PageTextureCache.h"

#include <gtest/gtest.h>

using namespace flipx;

namespace {

QImage img(int w, int h = 100)
{
    QImage i(w, h, QImage::Format_ARGB32_Premultiplied);
    i.fill(Qt::white);
    return i;
}

PageImageKey key(int page, int width = 100, quint64 doc = 1, int rotation = 0)
{
    return PageImageKey{doc, page, rotation, width};
}

constexpr qint64 kImageBytes = 100 * 100 * 4;

} // namespace

TEST(PageTextureCache, InsertFindAndByteAccounting)
{
    PageTextureCache cache(10 * kImageBytes);
    cache.insert(key(0), img(100));
    cache.insert(key(1), img(100));
    EXPECT_EQ(cache.count(), 2);
    EXPECT_EQ(cache.bytes(), 2 * kImageBytes);
    EXPECT_TRUE(cache.contains(key(0)));
    EXPECT_FALSE(cache.find(key(0)).isNull());
    EXPECT_TRUE(cache.find(key(5)).isNull());
    EXPECT_EQ(cache.hits(), 1u);
    EXPECT_EQ(cache.misses(), 1u);

    // Replacing an entry updates the accounting.
    cache.insert(key(0), img(100, 200));
    EXPECT_EQ(cache.count(), 2);
    EXPECT_EQ(cache.bytes(), 3 * kImageBytes);

    // Null images are ignored.
    cache.insert(key(7), QImage());
    EXPECT_FALSE(cache.contains(key(7)));

    cache.clear();
    EXPECT_EQ(cache.count(), 0);
    EXPECT_EQ(cache.bytes(), 0);
}

TEST(PageTextureCache, EvictsLeastRecentlyUsed)
{
    PageTextureCache cache(3 * kImageBytes);
    cache.insert(key(0), img(100));
    cache.insert(key(1), img(100));
    cache.insert(key(2), img(100));
    // Touch 0 so 1 becomes the oldest.
    ASSERT_FALSE(cache.find(key(0)).isNull());
    cache.insert(key(3), img(100));
    EXPECT_TRUE(cache.contains(key(0)));
    EXPECT_FALSE(cache.contains(key(1)));
    EXPECT_TRUE(cache.contains(key(2)));
    EXPECT_TRUE(cache.contains(key(3)));
    EXPECT_EQ(cache.bytes(), 3 * kImageBytes);

    cache.insert(key(4), img(100));
    EXPECT_FALSE(cache.contains(key(2)));
    EXPECT_LE(cache.bytes(), cache.byteLimit());
}

TEST(PageTextureCache, SetByteLimitTrims)
{
    PageTextureCache cache(10 * kImageBytes);
    for (int i = 0; i < 5; ++i)
        cache.insert(key(i), img(100));
    cache.setByteLimit(2 * kImageBytes);
    EXPECT_EQ(cache.count(), 2);
    EXPECT_TRUE(cache.contains(key(3)));
    EXPECT_TRUE(cache.contains(key(4)));
}

TEST(PageTextureCache, PinnedPagesSurviveEviction)
{
    PageTextureCache cache(2 * kImageBytes);
    cache.setPinned(1, {0, 1});
    cache.insert(key(0), img(100));
    cache.insert(key(1), img(100));
    cache.insert(key(2), img(100));
    cache.insert(key(3), img(100));
    EXPECT_TRUE(cache.contains(key(0)));
    EXPECT_TRUE(cache.contains(key(1)));
    // Unpinned newcomers are evicted while pins keep the cache over budget.
    EXPECT_FALSE(cache.contains(key(2)));
    // Same page number of another document is not pinned.
    cache.insert(key(0, 100, 2), img(100));
    EXPECT_FALSE(cache.contains(key(0, 100, 2)));
    // Once unpinned, page 0 is the least recently used evictable entry:
    // the next insert past the budget evicts it (page 1 stays pinned).
    cache.setPinned(1, {1});
    EXPECT_TRUE(cache.contains(key(0))); // exactly at budget, nothing to trim yet
    cache.insert(key(5), img(100));
    EXPECT_FALSE(cache.contains(key(0)));
    EXPECT_TRUE(cache.contains(key(1)));
    EXPECT_TRUE(cache.contains(key(5)));
    EXPECT_LE(cache.bytes(), cache.byteLimit());
}

TEST(PageTextureCache, BestPicksClosestUsefulWidth)
{
    PageTextureCache cache(100 * kImageBytes);
    cache.insert(key(3, 100), img(100));
    cache.insert(key(3, 200), img(200));
    cache.insert(key(3, 400), img(400));
    cache.insert(key(4, 150), img(150));
    EXPECT_EQ(cache.best(1, 3, 0, 400).width(), 400); // exact
    EXPECT_EQ(cache.best(1, 3, 0, 150).width(), 200); // smallest wider
    EXPECT_EQ(cache.best(1, 3, 0, 50).width(), 100);
    EXPECT_EQ(cache.best(1, 3, 0, 900).width(), 400); // widest smaller
    EXPECT_TRUE(cache.best(1, 3, 90, 400).isNull());  // other rotation
    EXPECT_TRUE(cache.best(2, 3, 0, 400).isNull());   // other document
    EXPECT_TRUE(cache.best(1, 9, 0, 400).isNull());   // other page
}

TEST(PageTextureCache, BestMarksMostRecentlyUsed)
{
    PageTextureCache cache(3 * kImageBytes);
    cache.insert(key(0), img(100));
    cache.insert(key(1), img(100));
    cache.insert(key(2), img(100));
    ASSERT_FALSE(cache.best(1, 0, 0, 100).isNull());
    cache.insert(key(3), img(100));
    EXPECT_TRUE(cache.contains(key(0)));
    EXPECT_FALSE(cache.contains(key(1)));
}

TEST(PageTextureCache, RemoveDocument)
{
    PageTextureCache cache(100 * kImageBytes);
    cache.insert(key(0, 100, 1), img(100));
    cache.insert(key(1, 100, 1), img(100));
    cache.insert(key(0, 100, 2), img(100));
    cache.setPinned(1, {0});
    cache.removeDocument(1);
    EXPECT_EQ(cache.count(), 1);
    EXPECT_EQ(cache.bytes(), kImageBytes);
    EXPECT_TRUE(cache.contains(key(0, 100, 2)));
    EXPECT_FALSE(cache.contains(key(0, 100, 1)));
}

TEST(PageTextureCache, KeyHashing)
{
    EXPECT_EQ(qHash(key(1, 100)), qHash(key(1, 100)));
    EXPECT_FALSE(key(1, 100) == key(1, 101));
    EXPECT_FALSE(key(1, 100, 1, 0) == key(1, 100, 1, 90));
}
