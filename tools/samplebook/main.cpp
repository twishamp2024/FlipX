// flipx_samplebook — writes an illustrated sample book (A5, 16 pages) used
// for screenshots, manual testing and demos. All text and artwork are
// generated here, so the repository ships no binary documents.
//
//   flipx_samplebook <output.pdf>
//
// The tool needs Qt Gui for fonts and painting but never opens a window; it
// selects the "offscreen" platform plugin unless QT_QPA_PLATFORM is set.

#include <QCoreApplication>
#include <QFont>
#include <QGuiApplication>
#include <QLinearGradient>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QRandomGenerator>
#include <QTextDocument>
#include <QTextOption>

#include <cmath>
#include <cstdio>

namespace {

constexpr int kDpi = 144;

struct Chapter {
    QString title;
    QString kicker;
    QColor tint;
    QStringList paragraphs;
};

QList<Chapter> chapters()
{
    return {
        {QStringLiteral("Morning Fibres"), QStringLiteral("Where paper begins"), QColor(0x2F, 0x6F, 0x6A),
         {QStringLiteral("Every sheet starts as a slurry: fibres suspended in water, stirred until they forget "
                         "which plant they came from. The papermaker dips a framed screen, lifts it level, and "
                         "gives it a short shake from side to side so that the fibres knit across one another."),
          QStringLiteral("That shake matters more than it seems. Fibres that settle in one direction give the "
                         "sheet a grain, and the grain decides how a page will bend. Fold with it and the crease "
                         "is soft; fold against it and the paper resists, cracking a little at the spine."),
          QStringLiteral("Bookbinders learn to feel the grain with their fingertips. A book whose pages run with "
                         "the grain opens flat and turns with a lazy curl. One bound the other way fights the "
                         "reader on every page and springs shut the moment it is set down."),
          QStringLiteral("The water drains, the sheet is couched onto felt, pressed, and hung to dry. What is "
                         "left is a thin mat of cellulose holding a memory of the screen in its surface: the "
                         "laid lines and chain lines you can still see when a page is held up to a window.")}},
        {QStringLiteral("The Weight of a Page"), QStringLiteral("On thickness and light"), QColor(0x8A, 0x4B, 0x2F),
         {QStringLiteral("Paper is sold by weight, and weight is a strange way to describe something meant to be "
                         "read. Yet a heavier sheet is more opaque, so the words on the back of a page do not "
                         "ghost through to the front, and the eye rests on a single quiet surface."),
          QStringLiteral("Too heavy, though, and a page stops behaving like a page. It turns as a board turns, "
                         "all at once, without the slow wave that travels from the corner to the spine. The best "
                         "book papers sit in a narrow band where they are light enough to drape and dense "
                         "enough to keep their secrets."),
          QStringLiteral("Light does the rest. A turning page catches it along the crest of its curve, so a "
                         "bright line runs across the paper while the hollow beneath falls into shadow. Painters "
                         "use the same trick to make a flat canvas look folded."),
          QStringLiteral("When the page settles, the shadow it cast is gone, and only the faint gutter shade "
                         "near the spine remains, a reminder that the book is a stack of curves held together "
                         "at one edge.")}},
        {QStringLiteral("Margins and Measure"), QStringLiteral("The quiet frame"), QColor(0x3D, 0x4F, 0x8A),
         {QStringLiteral("Old printers divided the page with compass and rule. The text block sat high and toward "
                         "the spine, the outer and lower margins were generous, and the two pages of a spread "
                         "were mirror images that read as one composed shape."),
          QStringLiteral("Generous margins are not waste. They give the thumbs somewhere to hold, keep the words "
                         "away from the curve of the gutter, and let the eye find the start of the next line "
                         "without hunting for it."),
          QStringLiteral("The measure, the length of a line, is the other half of the frame. Lines that are too "
                         "long tire the eye on its way back; lines that are too short chop sentences into "
                         "stutters. Somewhere around ten or twelve words the reading falls into a rhythm."),
          QStringLiteral("A good page disappears. The reader notices the story, not the frame around it, and "
                         "that invisibility is the whole achievement of the typographer.")}},
        {QStringLiteral("Folding Signatures"), QStringLiteral("How a book is gathered"), QColor(0x6B, 0x3F, 0x7A),
         {QStringLiteral("A printed sheet is not yet a book. It is folded in half, then in half again, and again, "
                         "until the pages fall into order as a small booklet called a signature. Sixteen pages "
                         "is common: one sheet, four folds, a neat little bundle."),
          QStringLiteral("The signatures are stacked, sewn through their folds, and glued at the back. That sewn "
                         "spine is why a well-made book can lie open: each signature hinges independently, so "
                         "the pages bend instead of the glue."),
          QStringLiteral("Look at the top edge of an old hardback and you can count the signatures as tiny "
                         "steps. Each one is a single sheet of paper that once lay flat on a press, its pages "
                         "printed upside down and back to front so that folding would set them right."),
          QStringLiteral("It is a small piece of geometry that every reader relies on and almost nobody sees.")}},
        {QStringLiteral("Turning"), QStringLiteral("The last gesture"), QColor(0x9A, 0x6B, 0x1F),
         {QStringLiteral("Watch someone read and you will see the gesture before the page moves: a finger slides "
                         "to the corner, lifts it a fraction, and holds it there while the last lines are read. "
                         "The page is already half turned in the reader's mind."),
          QStringLiteral("Then the corner rolls over. The curl travels across the sheet, the back of the page "
                         "comes into view, and for a moment two spreads share the same space. It takes less than "
                         "a second, and it is one of the oldest animations people know."),
          QStringLiteral("A screen does not need any of this. Pages could simply swap. But the turn tells the "
                         "reader where they are, how far they have come and which way they are going, and that "
                         "is worth keeping."),
          QStringLiteral("So the page curls, the light slides along its crest, the shadow falls and lifts, and "
                         "the next spread settles into place, ready to be read.")}},
    };
}

QFont serif(qreal pt, int weight = QFont::Normal, bool italic = false)
{
    QFont f(QStringLiteral("Georgia"));
    f.setStyleHint(QFont::Serif);
    f.setFamilies({QStringLiteral("Georgia"), QStringLiteral("Times New Roman"), QStringLiteral("DejaVu Serif"),
                   QStringLiteral("Liberation Serif"), QStringLiteral("Times")});
    f.setPointSizeF(pt);
    f.setWeight(QFont::Weight(weight));
    f.setItalic(italic);
    return f;
}

QFont sans(qreal pt, int weight = QFont::Normal)
{
    QFont f(QStringLiteral("Segoe UI"));
    f.setStyleHint(QFont::SansSerif);
    f.setFamilies({QStringLiteral("Segoe UI"), QStringLiteral("Helvetica Neue"), QStringLiteral("DejaVu Sans"),
                   QStringLiteral("Liberation Sans"), QStringLiteral("Arial")});
    f.setPointSizeF(pt);
    f.setWeight(QFont::Weight(weight));
    return f;
}

// Converts typographic points to device pixels of the writer.
qreal px(qreal points) { return points * kDpi / 72.0; }

const QColor kInk(0x2A, 0x25, 0x20);
const QColor kMuted(0x7A, 0x70, 0x66);
const QColor kPaper(0xFB, 0xF8, 0xF1);

void drawFolio(QPainter& p, const QRectF& page, int number, const QString& running)
{
    p.setPen(kMuted);
    p.setFont(sans(7.5));
    const QRectF foot(page.left() + px(42), page.bottom() - px(34), page.width() - px(84), px(14));
    const bool odd = (number % 2) == 1; // recto pages carry the folio on the right
    p.drawText(foot, (odd ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter, QString::number(number));
    p.setFont(sans(7, QFont::DemiBold));
    p.drawText(foot, Qt::AlignHCenter | Qt::AlignVCenter, running.toUpper());
}

// Abstract illustration: overlapping translucent sheets fanned like a
// turning page, tinted with the chapter colour.
void drawIllustration(QPainter& p, const QRectF& r, const QColor& tint, int seed)
{
    p.save();
    p.setClipRect(r);
    QLinearGradient sky(r.topLeft(), r.bottomLeft());
    sky.setColorAt(0, tint.lighter(185));
    sky.setColorAt(1, tint.lighter(140));
    p.fillRect(r, sky);

    QRandomGenerator rng(quint32(seed) * 7919u + 17u);
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF hinge(r.center().x(), r.bottom() + r.height() * 0.15);
    for (int i = 0; i < 7; ++i) {
        const qreal angle = -70 + i * 22 + rng.bounded(8.0);
        QColor c = tint;
        c.setAlphaF(0.18 + 0.08 * (i % 3));
        p.save();
        p.translate(hinge);
        p.rotate(angle);
        QPainterPath sheet;
        const qreal w = r.width() * 0.34;
        const qreal h = r.height() * 1.05;
        sheet.moveTo(0, 0);
        sheet.lineTo(w * 0.2, -h);
        sheet.quadTo(w * 0.75, -h * 1.04, w, -h * 0.9);
        sheet.lineTo(w * 0.45, 0);
        sheet.closeSubpath();
        p.fillPath(sheet, c);
        p.restore();
    }
    // Sun / lamp: concentric discs with constant alpha (PDF has no
    // per-stop alpha in gradients; QPdfWriter would flatten one to opaque).
    const QPointF sunCentre(r.left() + r.width() * 0.78, r.top() + r.height() * 0.28);
    p.setPen(Qt::NoPen);
    for (int ring = 4; ring >= 0; --ring) {
        const qreal radius = r.height() * (0.07 + 0.05 * ring);
        p.setBrush(QColor(255, 250, 235, ring == 0 ? 235 : 40));
        p.drawEllipse(sunCentre, radius, radius);
    }
    p.setBrush(Qt::NoBrush);
    p.restore();
    p.setPen(QPen(tint.darker(130), px(0.6)));
    p.setBrush(Qt::NoBrush);
    p.drawRect(r);
}

qreal drawParagraphs(QPainter& p, const QRectF& box, const QStringList& paragraphs, bool dropCap)
{
    QTextDocument doc;
    doc.setDocumentMargin(0);
    doc.setDefaultFont(serif(10.5));
    doc.setTextWidth(box.width());
    QString html = QStringLiteral("<div style='color:%1; line-height:145%;'>").arg(kInk.name());
    for (int i = 0; i < paragraphs.size(); ++i) {
        QString text = paragraphs.at(i).toHtmlEscaped();
        if (i == 0 && dropCap && !text.isEmpty()) {
            text = QStringLiteral("<span style='font-size:20pt; font-weight:600; color:%1;'>%2</span>%3")
                       .arg(kInk.name(), text.left(1), text.mid(1));
        }
        html += QStringLiteral("<p style='margin-bottom:9px; text-align:justify;%1'>%2</p>")
                    .arg(i == 0 ? QString() : QStringLiteral(" text-indent:18px;"), text);
    }
    html += QStringLiteral("</div>");
    doc.setHtml(html);
    p.save();
    p.translate(box.topLeft());
    doc.drawContents(&p, QRectF(0, 0, box.width(), box.height()));
    p.restore();
    return doc.size().height();
}

} // namespace

int main(int argc, char** argv)
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    const QStringList args = QCoreApplication::arguments();
    if (args.size() != 2) {
        std::fprintf(stderr, "usage: flipx_samplebook <output.pdf>\n");
        return 2;
    }

    QPdfWriter writer(args.at(1));
    writer.setResolution(kDpi);
    writer.setTitle(QStringLiteral("The Paper Garden"));
    writer.setCreator(QStringLiteral("FlipX sample book generator"));
    writer.setPageLayout(QPageLayout(QPageSize(QPageSize::A5), QPageLayout::Portrait, QMarginsF(0, 0, 0, 0)));

    QPainter p;
    if (!p.begin(&writer)) {
        std::fprintf(stderr, "cannot write %s\n", qPrintable(args.at(1)));
        return 1;
    }
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const QRectF page(0, 0, writer.width(), writer.height());
    const QRectF text = page.adjusted(px(46), px(54), -px(46), -px(60));
    const QList<Chapter> book = chapters();
    int pageNumber = 1;
    bool first = true;
    auto newPage = [&] {
        if (!first)
            writer.newPage();
        first = false;
        p.fillRect(page, kPaper);
    };

    // 1 — cover
    newPage();
    {
        QLinearGradient bg(page.topLeft(), page.bottomRight());
        bg.setColorAt(0, QColor(0x1E, 0x4D, 0x4A));
        bg.setColorAt(1, QColor(0x12, 0x2E, 0x33));
        p.fillRect(page, bg);
        drawIllustration(p, QRectF(page.left() + px(36), page.top() + px(150), page.width() - px(72), px(250)),
                         QColor(0xE0, 0xA4, 0x58), 1);
        p.setPen(QColor(0xF4, 0xEC, 0xDC));
        p.setFont(serif(30, QFont::DemiBold));
        p.drawText(QRectF(page.left(), page.top() + px(52), page.width(), px(50)), Qt::AlignHCenter,
                   QStringLiteral("The Paper Garden"));
        p.setFont(serif(11.5, QFont::Normal, true));
        p.drawText(QRectF(page.left(), page.top() + px(100), page.width(), px(24)), Qt::AlignHCenter,
                   QStringLiteral("Five short essays on pages and the turning of them"));
        p.setFont(sans(8.5, QFont::DemiBold));
        p.drawText(QRectF(page.left(), page.bottom() - px(70), page.width(), px(20)), Qt::AlignHCenter,
                   QStringLiteral("A FLIPX SAMPLE BOOK"));
    }
    ++pageNumber;

    // 2 — epigraph
    newPage();
    p.setPen(kMuted);
    p.setFont(serif(12, QFont::Normal, true));
    p.drawText(text.adjusted(px(20), px(160), -px(20), 0), Qt::AlignHCenter | Qt::TextWordWrap,
               QStringLiteral("“A book is a machine for turning pages,\nand every page is a small hinge.”"));
    ++pageNumber;

    // 3 — contents
    newPage();
    p.setPen(kInk);
    p.setFont(serif(20, QFont::DemiBold));
    p.drawText(QRectF(text.left(), text.top() + px(20), text.width(), px(36)), Qt::AlignLeft,
               QStringLiteral("Contents"));
    {
        qreal y = text.top() + px(80);
        int chapterPage = 5;
        for (int i = 0; i < book.size(); ++i) {
            p.setFont(sans(8, QFont::DemiBold));
            p.setPen(book.at(i).tint);
            p.drawText(QRectF(text.left(), y, px(30), px(20)), Qt::AlignLeft | Qt::AlignVCenter,
                       QString::number(i + 1));
            p.setFont(serif(12));
            p.setPen(kInk);
            p.drawText(QRectF(text.left() + px(28), y, text.width() - px(60), px(20)),
                       Qt::AlignLeft | Qt::AlignVCenter, book.at(i).title);
            p.setPen(kMuted);
            p.setFont(sans(9));
            p.drawText(QRectF(text.left(), y, text.width(), px(20)), Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(chapterPage));
            p.setFont(serif(9, QFont::Normal, true));
            p.drawText(QRectF(text.left() + px(28), y + px(18), text.width() - px(60), px(16)),
                       Qt::AlignLeft | Qt::AlignVCenter, book.at(i).kicker);
            y += px(52);
            chapterPage += 2;
        }
    }
    drawFolio(p, page, pageNumber++, QStringLiteral("The Paper Garden"));

    // 4 — half title
    newPage();
    p.setPen(kInk);
    p.setFont(serif(16, QFont::Normal, true));
    p.drawText(QRectF(page.left(), page.center().y() - px(20), page.width(), px(40)), Qt::AlignCenter,
               QStringLiteral("The Paper Garden"));
    ++pageNumber;

    // 5..14 — chapters (opening page + continuation page)
    for (int i = 0; i < book.size(); ++i) {
        const Chapter& ch = book.at(i);
        newPage();
        p.setPen(ch.tint);
        p.setFont(sans(8, QFont::DemiBold));
        p.drawText(QRectF(text.left(), text.top(), text.width(), px(16)), Qt::AlignLeft,
                   QStringLiteral("CHAPTER %1").arg(i + 1));
        p.setPen(kInk);
        p.setFont(serif(21, QFont::DemiBold));
        p.drawText(QRectF(text.left(), text.top() + px(18), text.width(), px(36)), Qt::AlignLeft, ch.title);
        p.setPen(kMuted);
        p.setFont(serif(10.5, QFont::Normal, true));
        p.drawText(QRectF(text.left(), text.top() + px(54), text.width(), px(18)), Qt::AlignLeft, ch.kicker);
        const QRectF art(text.left(), text.top() + px(84), text.width(), px(150));
        drawIllustration(p, art, ch.tint, i + 2);
        drawParagraphs(p, QRectF(text.left(), art.bottom() + px(20), text.width(), text.bottom() - art.bottom() - px(20)),
                       ch.paragraphs.mid(0, 2), true);
        drawFolio(p, page, pageNumber++, ch.title);

        newPage();
        drawParagraphs(p, QRectF(text.left(), text.top() + px(10), text.width(), text.height() * 0.62),
                       ch.paragraphs.mid(2), false);
        // Ornament under the text.
        p.setPen(QPen(ch.tint, px(0.8)));
        const qreal oy = text.top() + text.height() * 0.72;
        p.drawLine(QPointF(page.center().x() - px(40), oy), QPointF(page.center().x() + px(40), oy));
        p.setBrush(ch.tint);
        p.drawEllipse(QPointF(page.center().x(), oy), px(2.5), px(2.5));
        p.setBrush(Qt::NoBrush);
        drawFolio(p, page, pageNumber++, ch.title);
    }

    // 15 — colophon
    newPage();
    p.setPen(kMuted);
    p.setFont(serif(9.5, QFont::Normal, true));
    p.drawText(text.adjusted(px(20), text.height() * 0.55, -px(20), 0), Qt::AlignHCenter | Qt::TextWordWrap,
               QStringLiteral("This sample book was generated by FlipX's build tools.\n"
                              "Its text and illustrations are original and may be reused freely."));
    ++pageNumber;

    // 16 — back cover
    newPage();
    {
        QLinearGradient bg(page.topLeft(), page.bottomRight());
        bg.setColorAt(0, QColor(0x12, 0x2E, 0x33));
        bg.setColorAt(1, QColor(0x1E, 0x4D, 0x4A));
        p.fillRect(page, bg);
        p.setPen(QColor(0xF4, 0xEC, 0xDC, 200));
        p.setFont(serif(10.5, QFont::Normal, true));
        p.drawText(QRectF(page.left() + px(60), page.center().y() - px(40), page.width() - px(120), px(80)),
                   Qt::AlignCenter | Qt::TextWordWrap,
                   QStringLiteral("Paper, grain, margins, signatures, and the one gesture every reader knows."));
    }

    p.end();
    std::printf("wrote %s\n", qPrintable(args.at(1)));
    return 0;
}
