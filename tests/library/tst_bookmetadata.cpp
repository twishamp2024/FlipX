// BookMetadata: display titles from PDF metadata / file names, and the
// content fingerprint used to recognise moved files.
#include "library/BookMetadata.h"

#include "TestHelpers.h"

#include <gtest/gtest.h>

#include <QCryptographicHash>
#include <QFile>
#include <QtEndian>

#include <array>

using namespace flipx;

namespace {

PdfMetadata meta(const QString& title, const QString& author = {})
{
    PdfMetadata m;
    m.title = title;
    m.author = author;
    m.pageCount = 12;
    m.fileSize = 4096;
    return m;
}

bool writeBytes(const QString& path, const QByteArray& bytes)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return f.write(bytes) == bytes.size();
}

// Deterministic pseudo-random content (so head and tail differ).
QByteArray patternBytes(qsizetype size, quint32 seed)
{
    QByteArray out(size, Qt::Uninitialized);
    quint32 x = seed ? seed : 1u;
    for (qsizetype i = 0; i < size; ++i) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        out[i] = char(x & 0xFF);
    }
    return out;
}

QString referenceFingerprint(const QByteArray& content)
{
    constexpr qsizetype kChunk = 64 * 1024;
    QCryptographicHash hash(QCryptographicHash::Sha1);
    std::array<uchar, 8> size{};
    qToLittleEndian<quint64>(quint64(content.size()), size.data());
    hash.addData(QByteArrayView(size.data(), qsizetype(size.size())));
    hash.addData(content.left(kChunk));
    hash.addData(content.right(qMin(kChunk, content.size())));
    return QString::fromLatin1(hash.result().toHex());
}

} // namespace

// ------------------------------------------------------------ file names

TEST(TitleFromFileName, SplitsSeparatorsAndTitleCases)
{
    EXPECT_EQ(BookMetadata::titleFromFileName(QStringLiteral("C:/books/my_great-book.pdf")),
              QStringLiteral("My Great Book"));
    EXPECT_EQ(BookMetadata::titleFromFileName(QStringLiteral("/tmp/lord.of.the.rings.pdf")),
              QStringLiteral("Lord of the Rings"));
    EXPECT_EQ(BookMetadata::titleFromFileName(QStringLiteral("a  tale   of_two__cities.PDF")),
              QStringLiteral("A Tale of Two Cities"));
    // Minor words are capitalised at the start and the end.
    EXPECT_EQ(BookMetadata::titleFromFileName(QStringLiteral("the_road_to.pdf")), QStringLiteral("The Road To"));
}

TEST(TitleFromFileName, SplitsCamelCase)
{
    EXPECT_EQ(BookMetadata::titleFromFileName(QStringLiteral("myGreatBook.pdf")), QStringLiteral("My Great Book"));
    EXPECT_EQ(BookMetadata::titleFromFileName(QStringLiteral("HTMLParserGuide.pdf")),
              QStringLiteral("HTML Parser Guide"));
    EXPECT_EQ(BookMetadata::titleFromFileName(QStringLiteral("iPhone-manual.pdf")), QStringLiteral("iPhone Manual"));
}

TEST(TitleFromFileName, KeepsAcronymsAndTitleCasesShouting)
{
    EXPECT_EQ(BookMetadata::titleFromFileName(QStringLiteral("NASA_mission_report.pdf")),
              QStringLiteral("NASA Mission Report"));
    EXPECT_EQ(BookMetadata::titleFromFileName(QStringLiteral("THE_ART_OF_WAR.pdf")),
              QStringLiteral("The Art of War"));
    EXPECT_EQ(BookMetadata::titleFromFileName(QStringLiteral("PDF.pdf")), QStringLiteral("PDF"));
}

TEST(TitleFromFileName, HandlesNumbersAndDoubleExtensions)
{
    EXPECT_EQ(BookMetadata::titleFromFileName(QStringLiteral("2023_annual-report.pdf")),
              QStringLiteral("2023 Annual Report"));
    EXPECT_EQ(BookMetadata::titleFromFileName(QStringLiteral("report.docx.pdf")), QStringLiteral("Report"));
    EXPECT_EQ(BookMetadata::titleFromFileName(QStringLiteral("C:/x/___.pdf")), QStringLiteral("___.pdf"));
    EXPECT_EQ(BookMetadata::titleFromFileName(QString()), QStringLiteral("Untitled"));
}

// --------------------------------------------------------------- fromPdf

TEST(BookMetadataFromPdf, UsesMeaningfulMetadata)
{
    const BookMetadata m =
        BookMetadata::fromPdf(meta(QStringLiteral("The Art of War"), QStringLiteral("Sun Tzu")),
                              QStringLiteral("C:/books/aow_scan_v2.pdf"));
    EXPECT_EQ(m.title, QStringLiteral("The Art of War"));
    EXPECT_EQ(m.author, QStringLiteral("Sun Tzu"));
    EXPECT_EQ(m.pageCount, 12);
    EXPECT_EQ(m.fileSize, 4096);
    EXPECT_FALSE(m.encrypted);
}

TEST(BookMetadataFromPdf, RejectsJunkTitles)
{
    const QString file = QStringLiteral("C:/books/my_great-book.pdf");
    const QString expected = QStringLiteral("My Great Book");
    for (const char* junk : {"", "   ", "untitled", "Untitled", "Document1", "Untitled-3", "Presentation 2",
                             "Microsoft Word - Document1", "unknown", "---", "C:\\Users\\bob\\Desktop\\x.pdf",
                             "/home/bob/report.pdf", "my_great-book", "my_great-book.pdf", "My Great Book.pdf"}) {
        EXPECT_EQ(BookMetadata::fromPdf(meta(QString::fromLatin1(junk)), file).title, expected) << junk;
    }
}

TEST(BookMetadataFromPdf, StripsOfficePrefixAndExtension)
{
    const QString file = QStringLiteral("C:/books/ar2023.pdf");
    EXPECT_EQ(BookMetadata::fromPdf(meta(QStringLiteral("Microsoft Word - Annual Report.docx")), file).title,
              QStringLiteral("Annual Report"));
    EXPECT_EQ(BookMetadata::fromPdf(meta(QStringLiteral("Microsoft PowerPoint - Quarterly Review.pptx")), file).title,
              QStringLiteral("Quarterly Review"));
    EXPECT_EQ(BookMetadata::fromPdf(meta(QStringLiteral("Design Notes.doc")), file).title,
              QStringLiteral("Design Notes"));
}

TEST(BookMetadataFromPdf, SanitizesControlCharactersAndJunkAuthors)
{
    const QString file = QStringLiteral("C:/books/x.pdf");
    const BookMetadata m = BookMetadata::fromPdf(
        meta(QStringLiteral("\uFEFF  Moby\tDick\n "), QStringLiteral("Administrator")), file);
    EXPECT_EQ(m.title, QStringLiteral("Moby Dick"));
    EXPECT_TRUE(m.author.isEmpty());
    EXPECT_TRUE(BookMetadata::fromPdf(meta(QStringLiteral("Real Title"), QStringLiteral("unknown")), file)
                    .author.isEmpty());
    EXPECT_EQ(BookMetadata::fromPdf(meta(QStringLiteral("Real Title"), QStringLiteral("  Herman  Melville ")), file)
                  .author,
              QStringLiteral("Herman Melville"));
}

TEST(BookMetadataFromPdf, PassesThroughCountsAndEncryption)
{
    PdfMetadata m = meta(QStringLiteral("Secret"));
    m.pageCount = -5;
    m.encrypted = true;
    m.fileSize = 0;
    const QString path = test::tempFile(QStringLiteral("bookmetadata/size-probe.pdf"));
    ASSERT_TRUE(writeBytes(path, QByteArray(777, 'x')));
    const BookMetadata b = BookMetadata::fromPdf(m, path);
    EXPECT_EQ(b.pageCount, 0);
    EXPECT_TRUE(b.encrypted);
    EXPECT_EQ(b.fileSize, 777); // falls back to the file size on disk
}

// ----------------------------------------------------------- fingerprint

TEST(Fingerprint, MatchesDocumentedAlgorithmForSmallFiles)
{
    const QString path = test::tempFile(QStringLiteral("fingerprint/small.bin"));
    const QByteArray content = patternBytes(1000, 7);
    ASSERT_TRUE(writeBytes(path, content));
    const QString fp = fingerprintFile(path);
    EXPECT_EQ(fp.size(), 40);
    EXPECT_EQ(fp, referenceFingerprint(content));
}

TEST(Fingerprint, MatchesDocumentedAlgorithmForLargeFiles)
{
    const QString path = test::tempFile(QStringLiteral("fingerprint/large.bin"));
    const QByteArray content = patternBytes(300 * 1024 + 17, 11);
    ASSERT_TRUE(writeBytes(path, content));
    EXPECT_EQ(fingerprintFile(path), referenceFingerprint(content));
}

TEST(Fingerprint, StableAcrossCopiesAndCalls)
{
    const QByteArray content = patternBytes(200 * 1024, 3);
    const QString a = test::tempFile(QStringLiteral("fingerprint/copy-a.pdf"));
    const QString b = test::tempFile(QStringLiteral("fingerprint/other-dir/renamed copy.pdf"));
    ASSERT_TRUE(writeBytes(a, content));
    ASSERT_TRUE(writeBytes(b, content));
    const QString fa = fingerprintFile(a);
    EXPECT_FALSE(fa.isEmpty());
    EXPECT_EQ(fa, fingerprintFile(a));
    EXPECT_EQ(fa, fingerprintFile(b));
}

TEST(Fingerprint, DetectsChanges)
{
    const QByteArray content = patternBytes(200 * 1024, 5);
    const QString path = test::tempFile(QStringLiteral("fingerprint/changing.pdf"));
    ASSERT_TRUE(writeBytes(path, content));
    const QString original = fingerprintFile(path);

    QByteArray head = content;
    head[100] = char(head[100] ^ 0x01);
    ASSERT_TRUE(writeBytes(path, head));
    EXPECT_NE(fingerprintFile(path), original) << "change in the first 64 KiB";

    QByteArray tail = content;
    tail[tail.size() - 3] = char(tail[tail.size() - 3] ^ 0x80);
    ASSERT_TRUE(writeBytes(path, tail));
    EXPECT_NE(fingerprintFile(path), original) << "change in the last 64 KiB";

    ASSERT_TRUE(writeBytes(path, content + QByteArray(1, '\0')));
    EXPECT_NE(fingerprintFile(path), original) << "size change";

    ASSERT_TRUE(writeBytes(path, content));
    EXPECT_EQ(fingerprintFile(path), original);
}

TEST(Fingerprint, EmptyForUnreadableFiles)
{
    EXPECT_TRUE(fingerprintFile(test::tempFile(QStringLiteral("fingerprint/does-not-exist.pdf"))).isEmpty());
    EXPECT_TRUE(fingerprintFile(QString()).isEmpty());

    // An empty file is readable and has a well-defined fingerprint.
    const QString empty = test::tempFile(QStringLiteral("fingerprint/empty.pdf"));
    ASSERT_TRUE(writeBytes(empty, QByteArray()));
    EXPECT_EQ(fingerprintFile(empty), referenceFingerprint(QByteArray()));
}
