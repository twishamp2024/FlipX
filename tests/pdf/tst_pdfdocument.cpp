// Behaviour of IPdfDocument / PdfDocumentFactory through the public API only.

#include "PdfFixtureBuilder.h"
#include "TestHelpers.h"

#include "core/CancellationToken.h"
#include "pdf/IPdfDocument.h"
#include "pdf/PdfSearchEngine.h"
#include "pdf/pdfium/PdfiumLibrary.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QFileInfo>
#include <QImage>
#include <QTimeZone>

#include <atomic>
#include <iostream>
#include <thread>
#include <vector>

using namespace flipx;

namespace {

constexpr double kEps = 2e-3; // normalized units (~1.5 pt on a Letter page)

QString writeFixture(const QString& name, const PdfFixtureBuilder& builder)
{
    const QString path = test::tempFile(QStringLiteral("pdf/") + name);
    EXPECT_TRUE(builder.writeTo(path)) << path.toStdString();
    return path;
}

PdfDocumentPtr openOk(const QString& path, const QString& password = {})
{
    auto result = PdfDocumentFactory::open(path, password);
    EXPECT_TRUE(result.ok()) << (result.ok() ? std::string() : result.error().message.toStdString());
    return result.ok() ? result.value() : PdfDocumentPtr();
}

bool inUnitSquare(const QRectF& r)
{
    return r.left() >= 0.0 && r.top() >= 0.0 && r.right() <= 1.0 && r.bottom() <= 1.0 && r.width() >= 0.0
        && r.height() >= 0.0;
}

bool isInk(QRgb px)
{
    return qRed(px) < 160 && qGreen(px) < 160 && qBlue(px) < 160;
}

// Number of dark pixels in a normalized region of the image.
int inkIn(const QImage& img, const QRectF& normalized)
{
    const QRect r(QPoint(int(normalized.left() * img.width()), int(normalized.top() * img.height())),
                  QPoint(int(normalized.right() * img.width()) - 1, int(normalized.bottom() * img.height()) - 1));
    int count = 0;
    for (int y = std::max(0, r.top()); y <= std::min(img.height() - 1, r.bottom()); ++y)
        for (int x = std::max(0, r.left()); x <= std::min(img.width() - 1, r.right()); ++x)
            count += isInk(img.pixel(x, y)) ? 1 : 0;
    return count;
}

// Expected normalized rect of a page-space rect on an unrotated page.
QRectF expectedNormalized(const QRectF& pageRect, QSizeF pageSize)
{
    return QRectF(QPointF(pageRect.left() / pageSize.width(), 1.0 - pageRect.bottom() / pageSize.height()),
                  QPointF(pageRect.right() / pageSize.width(), 1.0 - pageRect.top() / pageSize.height()));
}

// Rotates a normalized rect by quarter turns clockwise.
QRectF rotateNormalized(const QRectF& r, int quarterTurns)
{
    QRectF out = r;
    for (int i = 0; i < ((quarterTurns % 4) + 4) % 4; ++i) // (u,v) -> (1-v, u)
        out = QRectF(QPointF(1.0 - out.bottom(), out.left()), QPointF(1.0 - out.top(), out.right()));
    return out;
}

void expectRectNear(const QRectF& actual, const QRectF& expected, double eps = kEps)
{
    EXPECT_NEAR(actual.left(), expected.left(), eps);
    EXPECT_NEAR(actual.top(), expected.top(), eps);
    EXPECT_NEAR(actual.right(), expected.right(), eps);
    EXPECT_NEAR(actual.bottom(), expected.bottom(), eps);
}

class PdfDocumentTest : public ::testing::Test {
protected:
    static void SetUpTestSuite()
    {
        s_sample = writeFixture(QStringLiteral("sample.pdf"), PdfFixtureBuilder::sampleBook(6));
    }
    static QString s_sample;
};
QString PdfDocumentTest::s_sample;

} // namespace

// ---------------------------------------------------------------------------
// Opening and error handling
// ---------------------------------------------------------------------------

TEST_F(PdfDocumentTest, OpensValidDocument)
{
    PdfDocumentPtr doc = openOk(s_sample);
    ASSERT_TRUE(doc);
    EXPECT_EQ(doc->pageCount(), 6);
    EXPECT_EQ(int(doc->pages().size()), 6);
    EXPECT_EQ(QFileInfo(doc->filePath()), QFileInfo(s_sample));
    EXPECT_TRUE(PdfDocumentFactory::looksLikePdf(s_sample));
}

TEST_F(PdfDocumentTest, InvalidInputsReturnErrors)
{
    const QString garbage = test::tempFile(QStringLiteral("bad/garbage.pdf"));
    const QString truncated = test::tempFile(QStringLiteral("bad/truncated.pdf"));
    const QString empty = test::tempFile(QStringLiteral("bad/empty.pdf"));
    const QString headerOnly = test::tempFile(QStringLiteral("bad/header.pdf"));
    ASSERT_TRUE(PdfFixtures::writeGarbage(garbage));
    ASSERT_TRUE(PdfFixtures::writeTruncated(truncated));
    ASSERT_TRUE(PdfFixtures::writeEmpty(empty));
    ASSERT_TRUE(PdfFixtures::writeHeaderOnly(headerOnly));

    EXPECT_EQ(PdfDocumentFactory::open(garbage).code(), ErrorCode::InvalidFormat);
    EXPECT_EQ(PdfDocumentFactory::open(truncated).code(), ErrorCode::InvalidFormat);
    EXPECT_EQ(PdfDocumentFactory::open(empty).code(), ErrorCode::InvalidFormat);
    EXPECT_EQ(PdfDocumentFactory::open(headerOnly).code(), ErrorCode::InvalidFormat);

    const QString missing = test::tempFile(QStringLiteral("bad/does-not-exist.pdf"));
    EXPECT_EQ(PdfDocumentFactory::open(missing).code(), ErrorCode::FileNotFound);
    EXPECT_EQ(PdfDocumentFactory::open(QString()).code(), ErrorCode::FileNotFound);

    const QString dir = QFileInfo(garbage).absolutePath();
    const auto dirResult = PdfDocumentFactory::open(dir);
    EXPECT_EQ(dirResult.code(), ErrorCode::FileUnreadable);
    ASSERT_FALSE(dirResult.ok());
    EXPECT_FALSE(dirResult.error().message.isEmpty());

    EXPECT_FALSE(PdfDocumentFactory::looksLikePdf(garbage));
    EXPECT_FALSE(PdfDocumentFactory::looksLikePdf(empty));
    EXPECT_FALSE(PdfDocumentFactory::looksLikePdf(missing));
    EXPECT_FALSE(PdfDocumentFactory::looksLikePdf(dir));
    EXPECT_TRUE(PdfDocumentFactory::looksLikePdf(headerOnly));
}

TEST_F(PdfDocumentTest, OpensUnicodePath)
{
    const QString path = writeFixture(QStringLiteral("Bücher книга/書 — book.pdf"),
                                      PdfFixtureBuilder::sampleBook(2));
    PdfDocumentPtr doc = openOk(path);
    ASSERT_TRUE(doc);
    EXPECT_EQ(doc->pageCount(), 2);
    EXPECT_TRUE(doc->pageText(1).contains(QStringLiteral("Page 2")));
}

TEST_F(PdfDocumentTest, LibraryIsReleasedWithLastDocument)
{
    {
        PdfDocumentPtr a = openOk(s_sample);
        PdfDocumentPtr b = openOk(s_sample);
        ASSERT_TRUE(a && b);
        EXPECT_GE(pdfium::PdfiumLibrary::liveInstances(), 1);
    }
    EXPECT_EQ(pdfium::PdfiumLibrary::liveInstances(), 0);
    // And it can be initialised again afterwards.
    PdfDocumentPtr again = openOk(s_sample);
    ASSERT_TRUE(again);
    EXPECT_TRUE(again->pageText(0).contains(QStringLiteral("Page 1")));
}

// ---------------------------------------------------------------------------
// Geometry
// ---------------------------------------------------------------------------

TEST_F(PdfDocumentTest, PageSizesIncludingMixedAndRotated)
{
    PdfFixtureBuilder b;
    b.addTextPage({QStringLiteral("Letter")}, QSizeF(612, 792));
    b.addTextPage({QStringLiteral("A4")}, QSizeF(595.28, 841.89));
    b.addTextPage({QStringLiteral("Landscape")}, QSizeF(800, 400));
    PdfFixtureBuilder::Page rotated;
    rotated.size = QSizeF(612, 792);
    rotated.rotate = 90;
    rotated.lines = {QStringLiteral("Rotated")};
    b.addPage(rotated);
    PdfFixtureBuilder::Page upside;
    upside.size = QSizeF(300, 500);
    upside.rotate = 180;
    b.addPage(upside);

    PdfDocumentPtr doc = openOk(writeFixture(QStringLiteral("sizes.pdf"), b));
    ASSERT_TRUE(doc);
    ASSERT_EQ(doc->pageCount(), 5);

    const auto near = [](QSizeF a, QSizeF e) {
        EXPECT_NEAR(a.width(), e.width(), 0.01);
        EXPECT_NEAR(a.height(), e.height(), 0.01);
    };
    near(doc->page(0).sizePoints, QSizeF(612, 792));
    near(doc->page(1).sizePoints, QSizeF(595.28, 841.89));
    near(doc->page(2).sizePoints, QSizeF(800, 400));
    // FPDF_GetPageSizeByIndexF already applies /Rotate: sizePoints is the
    // DISPLAYED size, so a portrait page with /Rotate 90 is landscape.
    near(doc->page(3).sizePoints, QSizeF(792, 612));
    near(doc->page(4).sizePoints, QSizeF(300, 500));

    EXPECT_EQ(doc->page(0).intrinsicRotation, 0);
    EXPECT_EQ(doc->page(3).intrinsicRotation, 1);
    EXPECT_EQ(doc->page(4).intrinsicRotation, 2);
    for (int i = 0; i < doc->pageCount(); ++i)
        EXPECT_EQ(doc->page(i).index, i);

    near(doc->page(3).displaySize(1), QSizeF(612, 792));
    near(doc->page(2).displaySize(3), QSizeF(400, 800));
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

TEST_F(PdfDocumentTest, RenderProducesExactSizeWithInkWhereTextIs)
{
    PdfDocumentPtr doc = openOk(s_sample);
    ASSERT_TRUE(doc);
    RenderOptions opts;
    opts.pixelSize = QSize(306, 396); // half of 612x792
    auto result = doc->renderPage(0, opts);
    ASSERT_TRUE(result.ok()) << result.error().message.toStdString();
    const QImage img = result.value();
    EXPECT_EQ(img.size(), QSize(306, 396));
    EXPECT_EQ(img.format(), QImage::Format_ARGB32_Premultiplied);

    // First text line: baseline at y = 792-72-12 = 708 pt, x from 72 pt.
    EXPECT_GT(inkIn(img, QRectF(QPointF(0.10, 0.08), QPointF(0.30, 0.12))), 10);
    // Bottom half and the left margin are blank paper.
    EXPECT_EQ(inkIn(img, QRectF(QPointF(0.0, 0.5), QPointF(1.0, 1.0))), 0);
    EXPECT_EQ(inkIn(img, QRectF(QPointF(0.0, 0.0), QPointF(0.10, 1.0))), 0);
    EXPECT_EQ(img.pixel(300, 390), qRgb(255, 255, 255));

    // Custom background colour.
    opts.background = QColor(10, 200, 30);
    auto green = doc->renderPage(0, opts);
    ASSERT_TRUE(green.ok());
    EXPECT_EQ(green.value().pixel(300, 390), qRgb(10, 200, 30));
}

TEST_F(PdfDocumentTest, RenderRotationSwapsDimensionsAndMovesContent)
{
    PdfDocumentPtr doc = openOk(s_sample);
    ASSERT_TRUE(doc);
    const PdfPage page = doc->page(0);
    const QSizeF disp = page.displaySize(1);
    EXPECT_NEAR(disp.width(), 792, 0.01);
    EXPECT_NEAR(disp.height(), 612, 0.01);

    RenderOptions opts;
    opts.pixelSize = QSize(396, 306);
    opts.viewRotation = 1;
    auto result = doc->renderPage(0, opts);
    ASSERT_TRUE(result.ok());
    const QImage img = result.value();
    EXPECT_EQ(img.size(), QSize(396, 306));
    // The top-left text block ends up at the top-RIGHT after a clockwise turn.
    const QRectF unrotatedText(QPointF(0.10, 0.08), QPointF(0.30, 0.12));
    EXPECT_GT(inkIn(img, rotateNormalized(unrotatedText, 1)), 10);
    EXPECT_EQ(inkIn(img, QRectF(QPointF(0.0, 0.0), QPointF(0.5, 1.0))), 0);

    // Intrinsic /Rotate is handled by PDFium: the displayed page is landscape.
    PdfFixtureBuilder b;
    PdfFixtureBuilder::Page rotated;
    rotated.rotate = 90;
    rotated.lines = {QStringLiteral("Rotated text line")};
    b.addPage(rotated);
    PdfDocumentPtr rdoc = openOk(writeFixture(QStringLiteral("rotated.pdf"), b));
    ASSERT_TRUE(rdoc);
    RenderOptions ropts;
    ropts.pixelSize = rdoc->page(0).sizePoints.toSize() / 2; // 396x306
    auto rres = rdoc->renderPage(0, ropts);
    ASSERT_TRUE(rres.ok());
    EXPECT_EQ(rres.value().size(), QSize(396, 306));
    EXPECT_GT(inkIn(rres.value(), rotateNormalized(QRectF(QPointF(0.10, 0.08), QPointF(0.30, 0.12)), 1)), 10);
}

TEST_F(PdfDocumentTest, RenderHonoursCancellationAndLimits)
{
    PdfDocumentPtr doc = openOk(s_sample);
    ASSERT_TRUE(doc);
    RenderOptions opts;
    opts.pixelSize = QSize(200, 260);

    CancellationSource source;
    source.cancel();
    EXPECT_EQ(doc->renderPage(0, opts, source.token()).code(), ErrorCode::Cancelled);

    RenderOptions huge;
    huge.pixelSize = QSize(20000, 10);
    EXPECT_EQ(doc->renderPage(0, huge).code(), ErrorCode::RenderFailed);
    huge.pixelSize = QSize(16384, 16384); // 268 MP > 256 MP
    EXPECT_EQ(doc->renderPage(0, huge).code(), ErrorCode::RenderFailed);
    huge.pixelSize = QSize(0, 100);
    EXPECT_EQ(doc->renderPage(0, huge).code(), ErrorCode::RenderFailed);
    huge.pixelSize = QSize(-5, -5);
    EXPECT_EQ(doc->renderPage(0, huge).code(), ErrorCode::RenderFailed);

    EXPECT_EQ(doc->renderPage(6, opts).code(), ErrorCode::OutOfRange);
    EXPECT_EQ(doc->renderPage(-1, opts).code(), ErrorCode::OutOfRange);

    // Options: grayscale / no annotations / LCD text all still render.
    opts.grayscale = true;
    opts.annotations = false;
    opts.lcdText = true;
    EXPECT_TRUE(doc->renderPage(0, opts).ok());
}

// ---------------------------------------------------------------------------
// Metadata
// ---------------------------------------------------------------------------

TEST_F(PdfDocumentTest, Metadata)
{
    PdfFixtureBuilder b = PdfFixtureBuilder::sampleBook(3);
    b.setTitle(QStringLiteral("A Title (with parens) \\ and backslash"))
        .setAuthor(QStringLiteral("Jane Döe"))
        .setSubject(QStringLiteral("Testing"))
        .setCreator(QStringLiteral("FlipX test suite"));
    const QString path = writeFixture(QStringLiteral("meta.pdf"), b);
    PdfDocumentPtr doc = openOk(path);
    ASSERT_TRUE(doc);
    const PdfMetadata m = doc->metadata();
    EXPECT_EQ(m.title, QStringLiteral("A Title (with parens) \\ and backslash"));
    EXPECT_EQ(m.author, QStringLiteral("Jane Döe"));
    EXPECT_EQ(m.subject, QStringLiteral("Testing"));
    EXPECT_EQ(m.creator, QStringLiteral("FlipX test suite"));
    EXPECT_EQ(m.producer, QStringLiteral("FlipX PdfFixtureBuilder"));
    EXPECT_TRUE(m.keywords.isEmpty());
    EXPECT_EQ(m.pageCount, 3);
    EXPECT_EQ(m.pdfVersion, 14);
    EXPECT_EQ(m.fileSize, QFileInfo(path).size());
    EXPECT_FALSE(m.encrypted);
    ASSERT_TRUE(m.creationDate.isValid());
    EXPECT_EQ(m.creationDate.toUTC(), QDateTime(QDate(2024, 1, 2), QTime(2, 4, 5), QTimeZone::UTC));
    EXPECT_FALSE(m.modificationDate.isValid());
}

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------

TEST_F(PdfDocumentTest, PageTextAndRanges)
{
    PdfDocumentPtr doc = openOk(s_sample);
    ASSERT_TRUE(doc);
    const QString text = doc->pageText(0);
    EXPECT_TRUE(text.startsWith(QStringLiteral("Page 1")));
    EXPECT_TRUE(text.contains(QStringLiteral("The quick brown fox jumps over the lazy dog.")));
    EXPECT_TRUE(text.contains(QStringLiteral("End of page 1.")));
    EXPECT_EQ(doc->charCount(0), text.size());

    EXPECT_EQ(doc->text(0, 0, 6), QStringLiteral("Page 1"));
    const int fox = int(text.indexOf(QStringLiteral("fox")));
    ASSERT_GE(fox, 0);
    EXPECT_EQ(doc->text(0, fox, 3), QStringLiteral("fox"));
    // Clamped ranges.
    EXPECT_EQ(doc->text(0, text.size() - 3, 100), text.right(3));
    EXPECT_TRUE(doc->text(0, text.size() + 5, 3).isEmpty());
    EXPECT_EQ(doc->text(0, -10, 6), QStringLiteral("Page 1"));

    // Out-of-range pages are harmless.
    EXPECT_EQ(doc->charCount(99), 0);
    EXPECT_TRUE(doc->pageText(-1).isEmpty());
    EXPECT_TRUE(doc->text(99, 0, 4).isEmpty());

    // Every page has its own text.
    for (int i = 0; i < doc->pageCount(); ++i)
        EXPECT_TRUE(doc->pageText(i).contains(QStringLiteral("Page %1").arg(i + 1)));
}

TEST_F(PdfDocumentTest, TextRectsAndCharIndexAt)
{
    PdfDocumentPtr doc = openOk(s_sample);
    ASSERT_TRUE(doc);
    const QString text = doc->pageText(0);
    const int quick = int(text.indexOf(QStringLiteral("quick")));
    ASSERT_GE(quick, 0);

    for (int rotation = 0; rotation < 4; ++rotation) {
        SCOPED_TRACE(rotation);
        const QList<QRectF> rects = doc->textRects(0, quick, 5, rotation);
        ASSERT_EQ(rects.size(), 1); // one word -> one merged rect
        const QRectF r = rects.first();
        EXPECT_TRUE(inUnitSquare(r));
        EXPECT_GT(r.width() * r.height(), 0.0);

        // The centre of the first character maps back to it.
        const QList<QRectF> first = doc->textRects(0, quick, 1, rotation);
        ASSERT_EQ(first.size(), 1);
        EXPECT_EQ(doc->charIndexAt(0, first.first().center(), rotation), quick);
        // A point in the empty bottom area hits nothing.
        EXPECT_EQ(doc->charIndexAt(0, rotateNormalized(QRectF(0.5, 0.9, 0.0, 0.0), rotation).topLeft(), rotation),
                  -1);
    }

    // Unrotated: second line, starting at x = 72 pt, baseline 692 pt.
    const QRectF line2 = doc->textRects(0, int(text.indexOf(QStringLiteral("The quick"))), 44, 0).value(0);
    EXPECT_NEAR(line2.left(), 72.0 / 612.0, 0.01);
    EXPECT_GT(line2.top(), (792.0 - 708.0) / 792.0);
    EXPECT_LT(line2.bottom(), (792.0 - 692.0 + 4.0) / 792.0);
    // Rotation is a pure rotation of the normalized rects.
    const QRectF line2r = doc->textRects(0, int(text.indexOf(QStringLiteral("The quick"))), 44, 1).value(0);
    expectRectNear(line2r, rotateNormalized(line2, 1));

    // A whole page selection yields one rect per line, all inside the page.
    const QList<QRectF> all = doc->textRects(0, 0, -1, 0);
    EXPECT_EQ(all.size(), 4);
    for (const QRectF& r : all)
        EXPECT_TRUE(inUnitSquare(r));
    for (int i = 1; i < all.size(); ++i)
        EXPECT_GT(all[i].top(), all[i - 1].top());

    EXPECT_TRUE(doc->textRects(0, 0, 0, 0).isEmpty());
    EXPECT_TRUE(doc->textRects(42, 0, 5, 0).isEmpty());
    EXPECT_EQ(doc->charIndexAt(42, QPointF(0.5, 0.5), 0), -1);
    EXPECT_EQ(doc->charIndexAt(0, QPointF(qQNaN(), 0.5), 0), -1);
}

// ---------------------------------------------------------------------------
// Search
// ---------------------------------------------------------------------------

TEST_F(PdfDocumentTest, FindInPageAndSearchAll)
{
    PdfDocumentPtr doc = openOk(s_sample);
    ASSERT_TRUE(doc);

    const QList<PdfSearchHit> page2 = doc->findInPage(2, QStringLiteral("needle"), SearchFlag::None);
    ASSERT_EQ(page2.size(), 2);
    for (const PdfSearchHit& hit : page2) {
        EXPECT_EQ(hit.page, 2);
        EXPECT_EQ(hit.charCount, 6);
        EXPECT_EQ(doc->text(2, hit.charIndex, hit.charCount), QStringLiteral("needle"));
        EXPECT_TRUE(hit.context.contains(QStringLiteral("needle")));
        EXPECT_LE(hit.context.size(), 6 + 2 * 40);
        EXPECT_FALSE(hit.context.contains(QLatin1Char('\n')));
        ASSERT_EQ(hit.rects.size(), 1);
        EXPECT_TRUE(inUnitSquare(hit.rects.first()));
    }
    EXPECT_LT(page2[0].charIndex, page2[1].charIndex);
    EXPECT_LT(page2[0].rects.first().top(), page2[1].rects.first().top());

    // Case-insensitive by default.
    QList<PdfSearchHit> all = PdfSearchEngine::searchAll(*doc, QStringLiteral("needle"));
    ASSERT_EQ(all.size(), 3);
    EXPECT_EQ(all[0].page, 2);
    EXPECT_EQ(all[1].page, 2);
    EXPECT_EQ(all[2].page, 4);
    EXPECT_EQ(PdfSearchEngine::searchAll(*doc, QStringLiteral("NEEDLE")).size(), 3);

    // MatchCase.
    EXPECT_EQ(PdfSearchEngine::searchAll(*doc, QStringLiteral("needle"), SearchFlag::MatchCase).size(), 2);
    const auto capital = PdfSearchEngine::searchAll(*doc, QStringLiteral("Needle"), SearchFlag::MatchCase);
    ASSERT_EQ(capital.size(), 1);
    EXPECT_EQ(capital[0].page, 4);

    // Multi-page counts: "Page" appears once per page as a heading plus once in
    // "End of page N." and on "one page at a time".
    EXPECT_EQ(PdfSearchEngine::searchAll(*doc, QStringLiteral("page")).size(), 6 * 3 + 1);
    EXPECT_EQ(PdfSearchEngine::searchAll(*doc, QStringLiteral("Page"), SearchFlag::MatchCase).size(), 6);
    EXPECT_EQ(PdfSearchEngine::searchAll(*doc, QStringLiteral("quick brown")).size(), 6);

    // Rects follow the requested rotation.
    const auto rotated = doc->findInPage(2, QStringLiteral("needle"), SearchFlag::None, 1);
    ASSERT_EQ(rotated.size(), 2);
    expectRectNear(rotated[0].rects.first(), rotateNormalized(page2[0].rects.first(), 1));

    // Nothing to find.
    EXPECT_TRUE(PdfSearchEngine::searchAll(*doc, QStringLiteral("zebra")).isEmpty());
    EXPECT_TRUE(PdfSearchEngine::searchAll(*doc, QString()).isEmpty());
    EXPECT_TRUE(PdfSearchEngine::searchAll(*doc, QStringLiteral("   ")).isEmpty());
    EXPECT_TRUE(doc->findInPage(99, QStringLiteral("needle"), SearchFlag::None).isEmpty());
}

TEST_F(PdfDocumentTest, WholeWordSearch)
{
    PdfFixtureBuilder b;
    b.addTextPage({QStringLiteral("A needle and needles and a needled thread."),
                   QStringLiteral("The last needle. Haystack, needle!")});
    PdfDocumentPtr doc = openOk(writeFixture(QStringLiteral("words.pdf"), b));
    ASSERT_TRUE(doc);
    EXPECT_EQ(doc->findInPage(0, QStringLiteral("needle"), SearchFlag::None).size(), 5);
    EXPECT_EQ(doc->findInPage(0, QStringLiteral("needle"), SearchFlag::WholeWord).size(), 3);
    EXPECT_EQ(doc->findInPage(0, QStringLiteral("NEEDLE"), SearchFlag::WholeWord).size(), 3);
    EXPECT_EQ(doc->findInPage(0, QStringLiteral("NEEDLE"), SearchFlag::WholeWord | SearchFlag::MatchCase).size(), 0);
    EXPECT_EQ(doc->findInPage(0, QStringLiteral("needles"), SearchFlag::WholeWord).size(), 1);
}

// ---------------------------------------------------------------------------
// Encryption
// ---------------------------------------------------------------------------

TEST_F(PdfDocumentTest, EncryptedWithUserPassword)
{
    PdfFixtureBuilder b = PdfFixtureBuilder::sampleBook(5);
    b.setTitle(QStringLiteral("Secret Title")).setEncryption(QStringLiteral("user123"), QStringLiteral("owner456"));
    b.setOutline({{QStringLiteral("Encrypted chapter"), 2, {}}});
    const QString path = writeFixture(QStringLiteral("encrypted.pdf"), b);

    EXPECT_EQ(PdfDocumentFactory::open(path).code(), ErrorCode::PasswordRequired);
    EXPECT_EQ(PdfDocumentFactory::open(path, QStringLiteral("wrong")).code(), ErrorCode::IncorrectPassword);

    PdfDocumentPtr doc = openOk(path, QStringLiteral("user123"));
    ASSERT_TRUE(doc);
    EXPECT_EQ(doc->pageCount(), 5);
    EXPECT_TRUE(doc->metadata().encrypted);
    EXPECT_EQ(doc->metadata().title, QStringLiteral("Secret Title"));
    EXPECT_TRUE(doc->pageText(2).contains(QStringLiteral("There is a needle hidden in this haystack.")));
    EXPECT_EQ(PdfSearchEngine::searchAll(*doc, QStringLiteral("needle")).size(), 3);
    const auto toc = doc->outline();
    ASSERT_EQ(toc.size(), 1u);
    EXPECT_EQ(toc[0].title, QStringLiteral("Encrypted chapter"));
    EXPECT_EQ(toc[0].page, 2);

    // The owner password opens it too.
    PdfDocumentPtr owner = openOk(path, QStringLiteral("owner456"));
    ASSERT_TRUE(owner);
    EXPECT_TRUE(owner->pageText(0).contains(QStringLiteral("Page 1")));
}

TEST_F(PdfDocumentTest, EncryptedWithEmptyUserPassword)
{
    PdfFixtureBuilder b = PdfFixtureBuilder::sampleBook(3);
    b.setTitle(QStringLiteral("Open but encrypted")).setEncryption(QString(), QStringLiteral("owner"));
    PdfFixtureBuilder::Page linkPage;
    linkPage.lines = {QStringLiteral("Links")};
    linkPage.links.append({QRectF(72, 600, 100, 20), -1, QStringLiteral("https://example.org/secret")});
    b.addPage(linkPage);
    const QString path = writeFixture(QStringLiteral("encrypted-empty.pdf"), b);

    PdfDocumentPtr doc = openOk(path);
    ASSERT_TRUE(doc);
    EXPECT_TRUE(doc->metadata().encrypted);
    EXPECT_EQ(doc->metadata().title, QStringLiteral("Open but encrypted"));
    EXPECT_TRUE(doc->pageText(1).contains(QStringLiteral("Page 2")));
    const auto links = doc->links(3);
    ASSERT_EQ(links.size(), 1);
    EXPECT_EQ(links[0].uri, QStringLiteral("https://example.org/secret"));
}

// ---------------------------------------------------------------------------
// Outline
// ---------------------------------------------------------------------------

TEST_F(PdfDocumentTest, Outline)
{
    PdfFixtureBuilder b = PdfFixtureBuilder::sampleBook(6);
    b.setOutline({
        {QStringLiteral("Chapter 1"), 0, {{QStringLiteral("Section 1.1"), 1, {}}, {QStringLiteral("Section 1.2"), 2, {}}}},
        {QStringLiteral("Chapter 2"), 3, {{QStringLiteral("Section 2.1"), 4, {{QStringLiteral("Deep (nested) \\ item"), 5, {}}}}}},
        {QStringLiteral("Appendix été"), 5, {}},
    });
    PdfDocumentPtr doc = openOk(writeFixture(QStringLiteral("outline.pdf"), b));
    ASSERT_TRUE(doc);
    const std::vector<PdfOutlineItem> toc = doc->outline();
    ASSERT_EQ(toc.size(), 3u);
    EXPECT_EQ(toc[0].title, QStringLiteral("Chapter 1"));
    EXPECT_EQ(toc[0].page, 0);
    ASSERT_EQ(toc[0].children.size(), 2u);
    EXPECT_EQ(toc[0].children[0].title, QStringLiteral("Section 1.1"));
    EXPECT_EQ(toc[0].children[0].page, 1);
    EXPECT_EQ(toc[0].children[1].title, QStringLiteral("Section 1.2"));
    EXPECT_EQ(toc[0].children[1].page, 2);
    EXPECT_EQ(toc[1].title, QStringLiteral("Chapter 2"));
    EXPECT_EQ(toc[1].page, 3);
    ASSERT_EQ(toc[1].children.size(), 1u);
    ASSERT_EQ(toc[1].children[0].children.size(), 1u);
    EXPECT_EQ(toc[1].children[0].children[0].title, QStringLiteral("Deep (nested) \\ item"));
    EXPECT_EQ(toc[1].children[0].children[0].page, 5);
    EXPECT_EQ(toc[2].title, QStringLiteral("Appendix été"));
    EXPECT_EQ(toc[2].page, 5);
    EXPECT_TRUE(toc[2].children.empty());

    // Cached: a second call returns the same tree.
    EXPECT_EQ(doc->outline().size(), 3u);

    PdfDocumentPtr plain = openOk(s_sample);
    ASSERT_TRUE(plain);
    EXPECT_TRUE(plain->outline().empty());
}

// ---------------------------------------------------------------------------
// Links
// ---------------------------------------------------------------------------

TEST_F(PdfDocumentTest, Links)
{
    const QRectF internalRect(72, 700, 128, 20);  // page space, origin bottom-left
    const QRectF externalRect(72, 600, 200, 16);
    const QString uri = QStringLiteral("https://example.com/flipx?a=1&b=(2)");

    PdfFixtureBuilder b = PdfFixtureBuilder::sampleBook(4);
    PdfFixtureBuilder::Page p;
    p.lines = {QStringLiteral("Page with links")};
    p.links = {{internalRect, 2, {}}, {externalRect, -1, uri}};
    b.addPage(p);
    PdfFixtureBuilder::Page rp = p;
    rp.rotate = 90;
    b.addPage(rp);

    PdfDocumentPtr doc = openOk(writeFixture(QStringLiteral("links.pdf"), b));
    ASSERT_TRUE(doc);
    ASSERT_EQ(doc->pageCount(), 6);
    EXPECT_TRUE(doc->links(0).isEmpty());
    EXPECT_TRUE(doc->links(42).isEmpty());

    const QSizeF letter(612, 792);
    for (int rotation = 0; rotation < 4; ++rotation) {
        SCOPED_TRACE(rotation);
        const QList<PdfLink> links = doc->links(4, rotation);
        ASSERT_EQ(links.size(), 2);
        const PdfLink* internal = links[0].kind == PdfLink::Kind::Internal ? &links[0] : &links[1];
        const PdfLink* external = links[0].kind == PdfLink::Kind::External ? &links[0] : &links[1];
        ASSERT_EQ(internal->kind, PdfLink::Kind::Internal);
        ASSERT_EQ(external->kind, PdfLink::Kind::External);
        EXPECT_EQ(internal->targetPage, 2);
        EXPECT_TRUE(internal->uri.isEmpty());
        EXPECT_EQ(external->uri, uri);
        EXPECT_TRUE(inUnitSquare(internal->rect));
        EXPECT_TRUE(inUnitSquare(external->rect));
        expectRectNear(internal->rect, rotateNormalized(expectedNormalized(internalRect, letter), rotation));
        expectRectNear(external->rect, rotateNormalized(expectedNormalized(externalRect, letter), rotation));

        // Intrinsic /Rotate 90 composes with the view rotation.
        const QList<PdfLink> rlinks = doc->links(5, rotation);
        ASSERT_EQ(rlinks.size(), 2);
        const PdfLink* rinternal = rlinks[0].kind == PdfLink::Kind::Internal ? &rlinks[0] : &rlinks[1];
        expectRectNear(rinternal->rect, rotateNormalized(expectedNormalized(internalRect, letter), rotation + 1));
    }
}

// ---------------------------------------------------------------------------
// Concurrency
// ---------------------------------------------------------------------------

TEST_F(PdfDocumentTest, ConcurrentRenderingAndExtractionFromTwoDocuments)
{
    PdfDocumentPtr a = openOk(s_sample);
    PdfFixtureBuilder other;
    for (int i = 0; i < 8; ++i)
        other.addTextPage({QStringLiteral("Other document page %1").arg(i + 1), QStringLiteral("needle %1").arg(i)});
    PdfDocumentPtr b = openOk(writeFixture(QStringLiteral("other.pdf"), other));
    ASSERT_TRUE(a && b);

    // Expected results computed single-threaded.
    std::vector<QString> textA, textB;
    for (int i = 0; i < a->pageCount(); ++i)
        textA.push_back(a->pageText(i));
    for (int i = 0; i < b->pageCount(); ++i)
        textB.push_back(b->pageText(i));

    constexpr int kThreads = 8;
    constexpr int kIterations = 25;
    std::atomic<int> failures{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&, t] {
            for (int it = 0; it < kIterations; ++it) {
                const bool useA = ((t + it) % 2) == 0;
                IPdfDocument& doc = useA ? *a : *b;
                const std::vector<QString>& expected = useA ? textA : textB;
                const int page = (t * 3 + it) % doc.pageCount();
                switch ((t + it) % 4) {
                case 0: {
                    RenderOptions o;
                    o.pixelSize = QSize(120 + t, 150 + it);
                    o.viewRotation = it % 4;
                    auto r = doc.renderPage(page, o);
                    if (!r.ok() || r.value().size() != o.pixelSize)
                        ++failures;
                    break;
                }
                case 1:
                    if (doc.pageText(page) != expected[size_t(page)])
                        ++failures;
                    break;
                case 2: {
                    const auto hits = doc.findInPage(page, QStringLiteral("needle"), SearchFlag::None);
                    if (hits.size() != expected[size_t(page)].count(QStringLiteral("needle"), Qt::CaseInsensitive))
                        ++failures;
                    break;
                }
                default: {
                    const int n = doc.charCount(page);
                    const auto rects = doc.textRects(page, 0, n, it % 4);
                    if (n != expected[size_t(page)].size() || rects.isEmpty())
                        ++failures;
                    (void)doc.links(page, it % 4);
                    (void)doc.outline();
                    break;
                }
                }
            }
        });
    }
    for (std::thread& th : threads)
        th.join();
    EXPECT_EQ(failures.load(), 0);
}

// Manual benchmark (run with --gtest_also_run_disabled_tests).
TEST_F(PdfDocumentTest, DISABLED_OpenLargeDocumentTiming)
{
    PdfFixtureBuilder b;
    QStringList lines;
    for (int l = 0; l < 45; ++l)
        lines << QStringLiteral("Line %1 of a reasonably long paragraph of body text in a large book.").arg(l);
    for (int i = 0; i < 1500; ++i)
        b.addTextPage(lines);
    const QString path = writeFixture(QStringLiteral("large.pdf"), b);
    QElapsedTimer t;
    t.start();
    PdfDocumentPtr doc = openOk(path);
    ASSERT_TRUE(doc);
    std::cout << "open of " << doc->pageCount() << " pages (" << QFileInfo(path).size() / 1024 << " KiB) took "
              << t.elapsed() << " ms" << std::endl;
}

// Manual benchmark: pages with very large content streams.
TEST_F(PdfDocumentTest, DISABLED_OpenHeavyContentTiming)
{
    PdfFixtureBuilder b;
    QStringList lines;
    for (int l = 0; l < 4000; ++l)
        lines << QStringLiteral("Heavy line %1 with plenty of characters to parse in the content stream.").arg(l);
    for (int i = 0; i < 60; ++i)
        b.addTextPage(lines);
    const QString path = writeFixture(QStringLiteral("heavy.pdf"), b);
    QElapsedTimer t;
    t.start();
    PdfDocumentPtr doc = openOk(path);
    ASSERT_TRUE(doc);
    std::cout << "open of " << doc->pageCount() << " heavy pages (" << QFileInfo(path).size() / 1024
              << " KiB) took " << t.elapsed() << " ms" << std::endl;
    t.restart();
    (void)doc->charCount(3);
    std::cout << "text page load took " << t.elapsed() << " ms" << std::endl;
}

// ---------------------------------------------------------------------------
// Robustness: corrupted files never crash, whatever API is used afterwards.
// ---------------------------------------------------------------------------

TEST_F(PdfDocumentTest, MutatedFilesNeverCrash)
{
    PdfFixtureBuilder b = PdfFixtureBuilder::sampleBook(3);
    b.setOutline({{QStringLiteral("Chapter"), 1, {{QStringLiteral("Child"), 2, {}}}}});
    PdfFixtureBuilder::Page p;
    p.lines = {QStringLiteral("links")};
    p.links = {{QRectF(72, 700, 100, 20), 1, {}}, {QRectF(72, 650, 100, 20), -1, QStringLiteral("https://x.y")}};
    b.addPage(p);
    const QByteArray original = b.build();

    QRandomGenerator rng(20240607u); // deterministic
    int opened = 0;
    for (int iter = 0; iter < 150; ++iter) {
        QByteArray data = original;
        const int edits = 1 + int(rng.bounded(8));
        for (int e = 0; e < edits; ++e) {
            const qsizetype pos = qsizetype(rng.bounded(quint32(data.size())));
            switch (rng.bounded(4)) {
            case 0: data[pos] = char(rng.bounded(256)); break;                  // byte flip
            case 1: data.remove(pos, qsizetype(rng.bounded(64))); break;        // deletion
            case 2: data.insert(pos, QByteArray(int(rng.bounded(32)), '9')); break; // insertion
            default: data.truncate(std::max<qsizetype>(16, pos)); break;        // truncation
            }
        }
        const QString path = test::tempFile(QStringLiteral("fuzz/m%1.pdf").arg(iter));
        QFile f(path);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write(data);
        f.close();

        auto result = PdfDocumentFactory::open(path);
        if (!result.ok()) {
            EXPECT_NE(result.code(), ErrorCode::None);
            EXPECT_FALSE(result.error().message.isEmpty());
            continue;
        }
        ++opened;
        PdfDocumentPtr doc = result.value();
        EXPECT_GT(doc->pageCount(), 0);
        (void)doc->metadata();
        (void)doc->outline();
        for (int page = 0; page < doc->pageCount(); ++page) {
            const QSizeF size = doc->page(page).sizePoints;
            EXPECT_TRUE(size.width() > 0 && size.height() > 0);
            RenderOptions o;
            o.pixelSize = QSize(61, 79);
            o.viewRotation = page;
            auto img = doc->renderPage(page, o);
            if (img.ok()) {
                EXPECT_EQ(img.value().size(), o.pixelSize);
            }
            const int n = doc->charCount(page);
            EXPECT_EQ(doc->pageText(page).size(), n);
            for (const QRectF& r : doc->textRects(page, 0, n, page))
                EXPECT_TRUE(inUnitSquare(r));
            (void)doc->charIndexAt(page, QPointF(0.2, 0.1), page);
            for (const PdfLink& l : doc->links(page, page)) {
                EXPECT_TRUE(inUnitSquare(l.rect));
                if (l.kind == PdfLink::Kind::Internal) {
                    EXPECT_TRUE(l.targetPage >= 0 && l.targetPage < doc->pageCount());
                }
            }
            (void)doc->findInPage(page, QStringLiteral("e"), SearchFlag::None, page);
        }
    }
    std::cout << opened << " of 150 mutated files opened" << std::endl;
}

// Launch, remote GoTo and JavaScript link actions are never surfaced; a
// GoToR's /D page number must not be mistaken for a page of this document.
TEST_F(PdfDocumentTest, UnsafeLinkActionsAreIgnored)
{
    const auto uri = [](int i) { return QStringLiteral("https://example.com/placeholder-placeholder-placeholder-%1").arg(i); };
    PdfFixtureBuilder b = PdfFixtureBuilder::sampleBook(4);
    PdfFixtureBuilder::Page p;
    p.lines = {QStringLiteral("Links")};
    for (int i = 0; i < 4; ++i)
        p.links.append({QRectF(72, 700 - 40 * i, 100, 20), -1, uri(i)});
    p.links.append({QRectF(300, 700, 100, 20), 1, {}});
    b.addPage(p);
    QByteArray pdf = b.build();

    const auto replaceAction = [&pdf](const QString& oldUri, QByteArray replacement) {
        const QByteArray old = "/S /URI /URI (" + oldUri.toLatin1() + ")";
        const qsizetype pos = pdf.indexOf(old);
        ASSERT_GE(pos, 0);
        ASSERT_LE(replacement.size(), old.size());
        replacement.append(QByteArray(old.size() - replacement.size(), ' ')); // keep xref offsets valid
        pdf.replace(pos, old.size(), replacement);
    };
    replaceAction(uri(0), "/S /Launch /F (C:\\Windows\\System32\\calc.exe)");
    replaceAction(uri(1), "/S /GoToR /F (other.pdf) /D [2 /Fit]");
    replaceAction(uri(2), "/S /JavaScript /JS (app.alert\\(1\\))");

    const QString path = test::tempFile(QStringLiteral("pdf/unsafe-links.pdf"));
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(pdf);
    f.close();

    PdfDocumentPtr doc = openOk(path);
    ASSERT_TRUE(doc);
    const QList<PdfLink> links = doc->links(4);
    ASSERT_EQ(links.size(), 2);
    int internal = 0, external = 0;
    for (const PdfLink& l : links) {
        if (l.kind == PdfLink::Kind::Internal) {
            ++internal;
            EXPECT_EQ(l.targetPage, 1);
        } else {
            ++external;
            EXPECT_EQ(l.uri, uri(3));
        }
    }
    EXPECT_EQ(internal, 1);
    EXPECT_EQ(external, 1);
}
