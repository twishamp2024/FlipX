// Private helpers of the PDFium backend, and the fixture generator itself.

#include "PdfFixtureBuilder.h"

#include "pdf/pdfium/PdfTextExtractor.h"
#include "pdf/pdfium/PdfiumDocument.h"
#include "pdf/pdfium/PdfiumLibrary.h"

#include <gtest/gtest.h>

#include <QRegularExpression>
#include <QTimeZone>

#include <atomic>
#include <thread>
#include <vector>

using namespace flipx;
using namespace flipx::pdfium;

// ---------------------------------------------------------------------------
// parsePdfDate
// ---------------------------------------------------------------------------

TEST(PdfDate, FullDateWithOffset)
{
    const QDateTime dt = parsePdfDate(QStringLiteral("D:20231231235958+05'30'"));
    ASSERT_TRUE(dt.isValid());
    EXPECT_EQ(dt.date(), QDate(2023, 12, 31));
    EXPECT_EQ(dt.time(), QTime(23, 59, 58));
    EXPECT_EQ(dt.offsetFromUtc(), 5 * 3600 + 30 * 60);
}

TEST(PdfDate, NegativeOffsetAndUtc)
{
    const QDateTime west = parsePdfDate(QStringLiteral("D:19991231120000-08'00'"));
    ASSERT_TRUE(west.isValid());
    EXPECT_EQ(west.offsetFromUtc(), -8 * 3600);
    EXPECT_EQ(west.toUTC(), QDateTime(QDate(1999, 12, 31), QTime(20, 0), QTimeZone::UTC));

    const QDateTime utc = parsePdfDate(QStringLiteral("D:20200229101112Z"));
    ASSERT_TRUE(utc.isValid());
    EXPECT_EQ(utc.offsetFromUtc(), 0);
    EXPECT_EQ(utc.date(), QDate(2020, 2, 29));

    // Offset without the apostrophes and minutes.
    const QDateTime bare = parsePdfDate(QStringLiteral("D:20200101000000+02"));
    ASSERT_TRUE(bare.isValid());
    EXPECT_EQ(bare.offsetFromUtc(), 2 * 3600);
}

TEST(PdfDate, PartialDates)
{
    EXPECT_EQ(parsePdfDate(QStringLiteral("D:2021")).date(), QDate(2021, 1, 1));
    EXPECT_EQ(parsePdfDate(QStringLiteral("D:202107")).date(), QDate(2021, 7, 1));
    EXPECT_EQ(parsePdfDate(QStringLiteral("20210704")).date(), QDate(2021, 7, 4));
    const QDateTime noZone = parsePdfDate(QStringLiteral("D:20210704153000"));
    ASSERT_TRUE(noZone.isValid());
    EXPECT_EQ(noZone.time(), QTime(15, 30));
}

TEST(PdfDate, RejectsGarbage)
{
    EXPECT_FALSE(parsePdfDate(QString()).isValid());
    EXPECT_FALSE(parsePdfDate(QStringLiteral("D:")).isValid());
    EXPECT_FALSE(parsePdfDate(QStringLiteral("yesterday")).isValid());
    EXPECT_FALSE(parsePdfDate(QStringLiteral("D:20211345")).isValid()); // month 13
    EXPECT_FALSE(parsePdfDate(QStringLiteral("D:20210231")).isValid()); // Feb 31
    EXPECT_FALSE(parsePdfDate(QStringLiteral("D:20210101250000")).isValid()); // hour 25
    EXPECT_FALSE(parsePdfDate(QStringLiteral("D:\u0662\u0660\u0662\u0661")).isValid()); // non-ASCII digits
}

// ---------------------------------------------------------------------------
// mergeLineRects
// ---------------------------------------------------------------------------

TEST(MergeLineRects, MergesAdjacentFragmentsOnOneLine)
{
    const QList<QRectF> in{QRectF(0.10, 0.10, 0.05, 0.02), QRectF(0.151, 0.101, 0.05, 0.02),
                           QRectF(0.205, 0.099, 0.05, 0.021)};
    const QList<QRectF> out = mergeLineRects(in, true);
    ASSERT_EQ(out.size(), 1);
    EXPECT_NEAR(out[0].left(), 0.10, 1e-9);
    EXPECT_NEAR(out[0].right(), 0.255, 1e-9);
}

TEST(MergeLineRects, KeepsSeparateLinesAndDistantFragments)
{
    const QList<QRectF> lines{QRectF(0.1, 0.10, 0.3, 0.02), QRectF(0.1, 0.13, 0.3, 0.02)};
    EXPECT_EQ(mergeLineRects(lines, true).size(), 2);

    const QList<QRectF> distant{QRectF(0.1, 0.10, 0.05, 0.02), QRectF(0.5, 0.10, 0.05, 0.02)};
    EXPECT_EQ(mergeLineRects(distant, true).size(), 2);

    // Vertical text lines (rotation 90/270): the along-line axis is y.
    const QList<QRectF> vertical{QRectF(0.80, 0.10, 0.02, 0.05), QRectF(0.80, 0.151, 0.02, 0.05)};
    EXPECT_EQ(mergeLineRects(vertical, false).size(), 1);
    EXPECT_EQ(mergeLineRects(vertical, true).size(), 2);

    EXPECT_TRUE(mergeLineRects({}, true).isEmpty());
}

// ---------------------------------------------------------------------------
// PdfiumLibrary / PdfiumLock
// ---------------------------------------------------------------------------

TEST(PdfiumLibraryTest, AcquireSharesOneInstance)
{
    EXPECT_EQ(PdfiumLibrary::liveInstances(), 0);
    {
        auto a = PdfiumLibrary::acquire();
        auto b = PdfiumLibrary::acquire();
        EXPECT_EQ(a.get(), b.get());
        EXPECT_EQ(PdfiumLibrary::liveInstances(), 1);
    }
    EXPECT_EQ(PdfiumLibrary::liveInstances(), 0);
}

TEST(PdfiumLibraryTest, ConcurrentAcquireAndRelease)
{
    std::vector<std::thread> threads;
    std::atomic<int> mismatches{0};
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&] {
            for (int i = 0; i < 50; ++i) {
                auto lib = PdfiumLibrary::acquire();
                if (!lib)
                    ++mismatches;
                PdfiumLock lock;
                if (!PdfiumLock::isHeldByCurrentThread())
                    ++mismatches;
            }
            if (PdfiumLock::isHeldByCurrentThread())
                ++mismatches;
        });
    }
    for (auto& th : threads)
        th.join();
    EXPECT_EQ(mismatches.load(), 0);
    EXPECT_EQ(PdfiumLibrary::liveInstances(), 0);
}

// ---------------------------------------------------------------------------
// PdfFixtureBuilder output structure
// ---------------------------------------------------------------------------

namespace {

// Verifies that every xref entry points exactly at "<n> 0 obj".
void expectValidXref(const QByteArray& pdf)
{
    ASSERT_TRUE(pdf.startsWith("%PDF-1.4\n%"));
    ASSERT_TRUE(pdf.endsWith("%%EOF\n"));
    const qsizetype sx = pdf.lastIndexOf("startxref\n");
    ASSERT_GT(sx, 0);
    const qsizetype xrefOffset = pdf.mid(sx + 10, pdf.indexOf('\n', sx + 10) - (sx + 10)).toLongLong();
    ASSERT_TRUE(pdf.mid(xrefOffset).startsWith("xref\n0 "));
    const qsizetype headerEnd = pdf.indexOf('\n', xrefOffset + 5);
    const int count = pdf.mid(xrefOffset + 7, headerEnd - (xrefOffset + 7)).toInt();
    ASSERT_GT(count, 3);
    const qsizetype entries = headerEnd + 1;
    EXPECT_EQ(pdf.mid(entries, 20), QByteArray("0000000000 65535 f \n"));
    for (int i = 1; i < count; ++i) {
        const QByteArray entry = pdf.mid(entries + 20 * i, 20);
        ASSERT_EQ(entry.size(), 20);
        ASSERT_TRUE(entry.endsWith(" 00000 n \n")) << entry.constData();
        const qsizetype off = entry.left(10).toLongLong();
        EXPECT_TRUE(pdf.mid(off).startsWith(QByteArray::number(i) + " 0 obj\n")) << "object " << i;
    }
    const QByteArray trailer = pdf.mid(entries + 20 * count, 200);
    EXPECT_TRUE(trailer.startsWith("trailer\n<< /Size " + QByteArray::number(count) + " /Root 1 0 R"));
    EXPECT_TRUE(trailer.contains("/ID [<"));
}

} // namespace

TEST(PdfFixtureBuilderTest, PlainFileHasExactXref)
{
    PdfFixtureBuilder b = PdfFixtureBuilder::sampleBook(3);
    b.setOutline({{QStringLiteral("One"), 0, {{QStringLiteral("One.A"), 1, {}}}}, {QStringLiteral("Two"), 2, {}}});
    PdfFixtureBuilder::Page p;
    p.links = {{QRectF(10, 10, 50, 50), 0, {}}, {QRectF(10, 100, 50, 50), -1, QStringLiteral("https://a.b/(c)")}};
    b.addPage(p);
    const QByteArray pdf = b.build();
    expectValidXref(pdf);
    EXPECT_TRUE(pdf.contains("/BaseFont /Helvetica /Encoding /WinAnsiEncoding"));
    EXPECT_TRUE(pdf.contains("(Page 1) Tj"));
    EXPECT_TRUE(pdf.contains("/URI (https://a.b/\\(c\\))"));
    EXPECT_TRUE(pdf.contains("/Subtype /Link"));
    EXPECT_TRUE(pdf.contains("/Type /Outlines"));
    EXPECT_FALSE(pdf.contains("/Encrypt"));
}

TEST(PdfFixtureBuilderTest, EncryptedFileHidesPlaintext)
{
    PdfFixtureBuilder b = PdfFixtureBuilder::sampleBook(2);
    b.setTitle(QStringLiteral("Very Secret Title")).setEncryption(QStringLiteral("pw"), QStringLiteral("owner"));
    const QByteArray pdf = b.build();
    expectValidXref(pdf);
    EXPECT_TRUE(pdf.contains("/Filter /Standard /V 1 /R 2 /Length 40"));
    EXPECT_TRUE(pdf.contains("/Encrypt "));
    EXPECT_FALSE(pdf.contains("Very Secret Title"));
    EXPECT_FALSE(pdf.contains("quick brown fox"));
    EXPECT_FALSE(pdf.contains("Page 1"));
    // Deterministic output.
    EXPECT_EQ(pdf, b.build());
}

TEST(PdfFixtureBuilderTest, EmptyBuilderStillProducesAPage)
{
    const QByteArray pdf = PdfFixtureBuilder().build();
    expectValidXref(pdf);
    EXPECT_TRUE(pdf.contains("/Count 1"));
}
