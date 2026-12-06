#include "PdfFixtureBuilder.h"

#include <QCryptographicHash>
#include <QFile>
#include <QRandomGenerator>
#include <QSaveFile>

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

// A tiny PDF 1.4 writer. Every object is serialised with its object number
// known, so strings and streams can be encrypted with the per-object RC4 key
// of the Standard Security Handler (ISO 32000-1, 7.6.3, algorithms 1-4).

namespace {

// ---------------------------------------------------------------------------
// RC4 / Standard Security Handler (revision 2)
// ---------------------------------------------------------------------------

QByteArray rc4(const QByteArray& key, const QByteArray& data)
{
    std::array<quint8, 256> s{};
    for (int i = 0; i < 256; ++i)
        s[size_t(i)] = quint8(i);
    if (key.isEmpty())
        return data;
    quint8 j = 0;
    for (int i = 0; i < 256; ++i) {
        j = quint8(j + s[size_t(i)] + quint8(key[i % key.size()]));
        std::swap(s[size_t(i)], s[j]);
    }
    QByteArray out(data.size(), Qt::Uninitialized);
    quint8 a = 0, b = 0;
    for (qsizetype k = 0; k < data.size(); ++k) {
        a = quint8(a + 1);
        b = quint8(b + s[a]);
        std::swap(s[a], s[b]);
        const quint8 ks = s[quint8(s[a] + s[b])];
        out[k] = char(quint8(data[k]) ^ ks);
    }
    return out;
}

QByteArray md5(const QByteArray& data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Md5);
}

// Padding string from algorithm 2, step a.
const QByteArray& passwordPadding()
{
    static const QByteArray pad = QByteArray::fromHex(
        "28BF4E5E4E758A4164004E56FFFA01082E2E00B6D0683E802F0CA9FE6453697A");
    return pad;
}

// Password bytes (PDFDocEncoding ~ Latin-1), padded/truncated to 32 bytes.
QByteArray padPassword(const QString& password)
{
    QByteArray p = password.toLatin1().left(32);
    p.append(passwordPadding().left(32 - p.size()));
    return p;
}

QByteArray littleEndian32(qint32 v)
{
    const auto u = quint32(v);
    QByteArray b(4, Qt::Uninitialized);
    for (int i = 0; i < 4; ++i)
        b[i] = char((u >> (8 * i)) & 0xFF);
    return b;
}

struct SecurityHandler {
    static constexpr qint32 kPermissions = -4; // bits 3.. set: every permission granted
    QByteArray fileKey; // 5 bytes (40-bit)
    QByteArray o;
    QByteArray u;

    SecurityHandler(const QString& userPassword, const QString& ownerPassword, const QByteArray& firstId)
    {
        // Algorithm 3: owner password entry (revision 2).
        const QString ownerOrUser = ownerPassword.isEmpty() ? userPassword : ownerPassword;
        const QByteArray ownerKey = md5(padPassword(ownerOrUser)).left(5);
        o = rc4(ownerKey, padPassword(userPassword));

        // Algorithm 2: file encryption key (revision 2: no 50 rounds).
        QByteArray input = padPassword(userPassword);
        input += o;
        input += littleEndian32(kPermissions);
        input += firstId;
        fileKey = md5(input).left(5);

        // Algorithm 4: user password entry (revision 2).
        u = rc4(fileKey, passwordPadding());
    }

    // Algorithm 1: per-object key, n + 5 = 10 bytes for a 40-bit file key.
    QByteArray objectKey(int objectNumber, int generation = 0) const
    {
        QByteArray k = fileKey;
        k += char(objectNumber & 0xFF);
        k += char((objectNumber >> 8) & 0xFF);
        k += char((objectNumber >> 16) & 0xFF);
        k += char(generation & 0xFF);
        k += char((generation >> 8) & 0xFF);
        return md5(k).left(std::min<qsizetype>(fileKey.size() + 5, 16));
    }
};

// ---------------------------------------------------------------------------
// Serialisation helpers
// ---------------------------------------------------------------------------

QByteArray num(double v)
{
    if (std::abs(v - std::round(v)) < 1e-9)
        return QByteArray::number(qint64(std::llround(v)));
    QByteArray s = QByteArray::number(v, 'f', 4);
    while (s.endsWith('0'))
        s.chop(1);
    if (s.endsWith('.'))
        s.chop(1);
    return s;
}

QByteArray ref(int objectNumber)
{
    return QByteArray::number(objectNumber) + " 0 R";
}

QByteArray escapeLiteral(const QByteArray& raw)
{
    QByteArray out;
    out.reserve(raw.size() + 8);
    for (const char c : raw) {
        switch (c) {
        case '\\': out += "\\\\"; break;
        case '(': out += "\\("; break;
        case ')': out += "\\)"; break;
        case '\r': out += "\\r"; break;
        case '\n': out += "\\n"; break;
        default: out += c; break;
        }
    }
    return out;
}

// Text string bytes: PDFDocEncoding for ASCII, otherwise UTF-16BE with BOM.
QByteArray textStringBytes(const QString& s)
{
    bool ascii = true;
    for (const QChar c : s) {
        if (c.unicode() >= 0x80) {
            ascii = false;
            break;
        }
    }
    if (ascii)
        return s.toLatin1();
    QByteArray b("\xFE\xFF", 2);
    for (const QChar c : s) {
        b += char((c.unicode() >> 8) & 0xFF);
        b += char(c.unicode() & 0xFF);
    }
    return b;
}

// Text shown with a WinAnsi Type1 font: Latin-1 bytes, '?' for anything else.
QByteArray winAnsiBytes(const QString& s)
{
    QByteArray b;
    b.reserve(s.size());
    for (const QChar c : s)
        b += (c.unicode() >= 0x20 && c.unicode() <= 0xFF && c.unicode() != 0x7F) ? char(c.unicode()) : '?';
    return b;
}

// Collects the objects of one file and writes header, body, xref and trailer.
class PdfWriter {
public:
    explicit PdfWriter(const SecurityHandler* security) : m_security(security) {}

    int reserve()
    {
        m_bodies.emplace_back();
        return int(m_bodies.size()); // object numbers start at 1
    }
    void set(int objectNumber, QByteArray body) { m_bodies[size_t(objectNumber - 1)] = std::move(body); }

    // A string belonging to object `objectNumber` (encrypted when needed).
    QByteArray string(int objectNumber, const QByteArray& raw) const
    {
        if (m_security && objectNumber > 0)
            return '<' + rc4(m_security->objectKey(objectNumber), raw).toHex() + '>';
        return '(' + escapeLiteral(raw) + ')';
    }
    QByteArray textString(int objectNumber, const QString& s) const { return string(objectNumber, textStringBytes(s)); }

    QByteArray stream(int objectNumber, const QByteArray& extraDict, const QByteArray& data) const
    {
        const QByteArray payload = m_security ? rc4(m_security->objectKey(objectNumber), data) : data;
        return "<< /Length " + QByteArray::number(payload.size()) + extraDict + " >>\nstream\n" + payload
            + "\nendstream";
    }

    QByteArray finish(int rootObject, int infoObject, int encryptObject, const QByteArray& fileId) const
    {
        QByteArray out("%PDF-1.4\n%\xE2\xE3\xCF\xD3\n");
        std::vector<qint64> offsets;
        offsets.reserve(m_bodies.size());
        for (size_t i = 0; i < m_bodies.size(); ++i) {
            offsets.push_back(out.size());
            out += QByteArray::number(qulonglong(i + 1)) + " 0 obj\n" + m_bodies[i] + "\nendobj\n";
        }
        const qint64 xrefOffset = out.size();
        out += "xref\n0 " + QByteArray::number(qulonglong(m_bodies.size() + 1)) + '\n';
        out += "0000000000 65535 f \n";
        for (const qint64 off : offsets)
            out += QByteArray::number(off).rightJustified(10, '0') + " 00000 n \n";
        out += "trailer\n<< /Size " + QByteArray::number(qulonglong(m_bodies.size() + 1)) + " /Root " + ref(rootObject);
        if (infoObject > 0)
            out += " /Info " + ref(infoObject);
        if (encryptObject > 0)
            out += " /Encrypt " + ref(encryptObject);
        const QByteArray idHex = '<' + fileId.toHex() + '>';
        out += " /ID [" + idHex + ' ' + idHex + "] >>\n";
        out += "startxref\n" + QByteArray::number(xrefOffset) + "\n%%EOF\n";
        return out;
    }

private:
    const SecurityHandler* m_security;
    std::vector<QByteArray> m_bodies;
};

int countOutline(const QList<PdfFixtureBuilder::OutlineEntry>& entries)
{
    int n = 0;
    for (const auto& e : entries)
        n += 1 + countOutline(e.children);
    return n;
}

struct OutlineNode {
    int object = 0;
    const PdfFixtureBuilder::OutlineEntry* entry = nullptr;
    std::vector<OutlineNode> children;
};

// First pass: assigns object numbers to every outline entry.
std::vector<OutlineNode> assignOutline(PdfWriter& w, const QList<PdfFixtureBuilder::OutlineEntry>& entries)
{
    std::vector<OutlineNode> nodes;
    nodes.reserve(size_t(entries.size()));
    for (const auto& e : entries) {
        OutlineNode n;
        n.object = w.reserve();
        n.entry = &e;
        nodes.push_back(std::move(n));
    }
    for (OutlineNode& n : nodes)
        n.children = assignOutline(w, n.entry->children);
    return nodes;
}

// Second pass: writes the items with /Parent /Prev /Next /First /Last /Count.
void writeOutline(PdfWriter& w, const std::vector<OutlineNode>& nodes, int parent,
                  const std::function<QByteArray(int)>& pageRef)
{
    for (size_t i = 0; i < nodes.size(); ++i) {
        const OutlineNode& n = nodes[i];
        QByteArray d = "<< /Title " + w.textString(n.object, n.entry->title) + " /Parent " + ref(parent);
        if (i > 0)
            d += " /Prev " + ref(nodes[i - 1].object);
        if (i + 1 < nodes.size())
            d += " /Next " + ref(nodes[i + 1].object);
        if (!n.children.empty()) {
            d += " /First " + ref(n.children.front().object) + " /Last " + ref(n.children.back().object)
                + " /Count " + QByteArray::number(countOutline(n.entry->children));
        }
        d += " /Dest [" + pageRef(n.entry->page) + " /Fit] >>";
        w.set(n.object, d);
        writeOutline(w, n.children, n.object, pageRef);
    }
}

bool writeBytes(const QString& filePath, const QByteArray& data)
{
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    if (file.write(data) != data.size())
        return false;
    return file.commit();
}

} // namespace

// ---------------------------------------------------------------------------
// PdfFixtureBuilder
// ---------------------------------------------------------------------------

PdfFixtureBuilder& PdfFixtureBuilder::addPage(const Page& page)
{
    m_pages.append(page);
    return *this;
}

PdfFixtureBuilder& PdfFixtureBuilder::addTextPage(const QStringList& lines, QSizeF size)
{
    Page p;
    p.size = size;
    p.lines = lines;
    return addPage(p);
}

PdfFixtureBuilder& PdfFixtureBuilder::setTitle(const QString& title)
{
    m_title = title;
    return *this;
}

PdfFixtureBuilder& PdfFixtureBuilder::setAuthor(const QString& author)
{
    m_author = author;
    return *this;
}

PdfFixtureBuilder& PdfFixtureBuilder::setSubject(const QString& subject)
{
    m_subject = subject;
    return *this;
}

PdfFixtureBuilder& PdfFixtureBuilder::setCreator(const QString& creator)
{
    m_creator = creator;
    return *this;
}

PdfFixtureBuilder& PdfFixtureBuilder::setOutline(const QList<OutlineEntry>& entries)
{
    m_outline = entries;
    return *this;
}

PdfFixtureBuilder& PdfFixtureBuilder::setEncryption(const QString& userPassword, const QString& ownerPassword)
{
    m_encrypt = true;
    m_userPassword = userPassword;
    m_ownerPassword = ownerPassword;
    return *this;
}

QByteArray PdfFixtureBuilder::build() const
{
    // A PDF needs at least one page; an empty builder yields one blank page.
    QList<Page> pages = m_pages;
    if (pages.isEmpty())
        pages.append(Page{});

    // Deterministic file identifier (the first /ID element feeds the key).
    QByteArray idSeed("FlipX test fixture");
    idSeed += m_title.toUtf8() + m_author.toUtf8() + QByteArray::number(pages.size());
    for (const Page& p : std::as_const(pages))
        idSeed += p.lines.join(QLatin1Char('\n')).toUtf8();
    const QByteArray fileId = md5(idSeed);

    std::unique_ptr<SecurityHandler> security;
    if (m_encrypt)
        security = std::make_unique<SecurityHandler>(m_userPassword, m_ownerPassword, fileId);
    PdfWriter w(security.get());

    // Reserve object numbers up front so cross references are known.
    const int catalog = w.reserve();
    const int pagesRoot = w.reserve();
    const int font = w.reserve();
    struct PageObjects {
        int page = 0;
        int content = 0;
        QList<int> annots;
    };
    std::vector<PageObjects> pageObjs;
    for (const Page& p : std::as_const(pages)) {
        PageObjects po;
        po.page = w.reserve();
        po.content = w.reserve();
        for (qsizetype i = 0; i < p.links.size(); ++i)
            po.annots.append(w.reserve());
        pageObjs.push_back(po);
    }
    const bool hasInfo = !m_title.isEmpty() || !m_author.isEmpty() || !m_subject.isEmpty() || !m_creator.isEmpty();
    const int info = hasInfo ? w.reserve() : 0;
    const int outlineRoot = m_outline.isEmpty() ? 0 : w.reserve();
    const int encrypt = security ? w.reserve() : 0;

    const auto pageRef = [&](int index) -> QByteArray {
        const int clamped = std::clamp(index, 0, int(pageObjs.size()) - 1);
        return ref(pageObjs[size_t(clamped)].page);
    };

    // Shared objects.
    w.set(font, "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");
    QByteArray kids;
    for (const PageObjects& po : pageObjs)
        kids += ref(po.page) + ' ';
    w.set(pagesRoot, "<< /Type /Pages /Kids [" + kids.trimmed() + "] /Count " + QByteArray::number(qulonglong(pageObjs.size()))
                         + " >>");
    QByteArray catalogDict = "<< /Type /Catalog /Pages " + ref(pagesRoot);
    if (outlineRoot)
        catalogDict += " /Outlines " + ref(outlineRoot) + " /PageMode /UseOutlines";
    w.set(catalog, catalogDict + " >>");

    // Pages, content streams and link annotations.
    for (qsizetype i = 0; i < pages.size(); ++i) {
        const Page& p = pages[i];
        const PageObjects& po = pageObjs[size_t(i)];

        QByteArray content;
        if (!p.lines.isEmpty()) {
            constexpr double kFontSize = 12.0;
            constexpr double kLeading = 16.0;
            constexpr double kMargin = 72.0;
            content += "BT\n/F1 " + num(kFontSize) + " Tf\n" + num(kLeading) + " TL\n" + num(kMargin) + ' '
                + num(p.size.height() - kMargin - kFontSize) + " Td\n";
            for (qsizetype l = 0; l < p.lines.size(); ++l) {
                if (l > 0)
                    content += "T*\n";
                content += '(' + escapeLiteral(winAnsiBytes(p.lines[l])) + ") Tj\n";
            }
            content += "ET\n";
        }
        w.set(po.content, w.stream(po.content, QByteArray(), content));

        QByteArray pageDict = "<< /Type /Page /Parent " + ref(pagesRoot) + " /MediaBox [0 0 " + num(p.size.width())
            + ' ' + num(p.size.height()) + "] /Resources << /Font << /F1 " + ref(font) + " >> >> /Contents "
            + ref(po.content);
        const int rotate = ((p.rotate % 360) + 360) % 360;
        if (rotate != 0)
            pageDict += " /Rotate " + QByteArray::number(rotate);
        if (!po.annots.isEmpty()) {
            QByteArray annots;
            for (const int a : po.annots)
                annots += ref(a) + ' ';
            pageDict += " /Annots [" + annots.trimmed() + ']';
        }
        w.set(po.page, pageDict + " >>");

        for (qsizetype l = 0; l < p.links.size(); ++l) {
            const Link& link = p.links[l];
            const int obj = po.annots[l];
            const QRectF r = link.rect.normalized();
            QByteArray annot = "<< /Type /Annot /Subtype /Link /Rect [" + num(r.left()) + ' ' + num(r.top()) + ' '
                + num(r.right()) + ' ' + num(r.bottom()) + "] /Border [0 0 0]";
            if (!link.uri.isEmpty())
                annot += " /A << /S /URI /URI " + w.string(obj, link.uri.toUtf8()) + " >>";
            else if (link.targetPage >= 0)
                annot += " /Dest [" + pageRef(link.targetPage) + " /Fit]";
            w.set(obj, annot + " >>");
        }
    }

    // Document information dictionary.
    if (info) {
        QByteArray d = "<<";
        const auto add = [&](const char* key, const QString& value) {
            if (!value.isEmpty())
                d += QByteArray(" /") + key + ' ' + w.textString(info, value);
        };
        add("Title", m_title);
        add("Author", m_author);
        add("Subject", m_subject);
        add("Creator", m_creator);
        d += " /Producer " + w.textString(info, QStringLiteral("FlipX PdfFixtureBuilder"));
        d += " /CreationDate " + w.string(info, "D:20240102030405+01'00'");
        w.set(info, d + " >>");
    }

    // Outline tree: every item open, /Count = number of visible descendants.
    if (outlineRoot) {
        const std::vector<OutlineNode> roots = assignOutline(w, m_outline);
        w.set(outlineRoot, "<< /Type /Outlines /First " + ref(roots.front().object) + " /Last "
                               + ref(roots.back().object) + " /Count " + QByteArray::number(countOutline(m_outline))
                               + " >>");
        writeOutline(w, roots, outlineRoot, pageRef);
    }

    // The /Encrypt dictionary itself is never encrypted.
    if (encrypt) {
        w.set(encrypt, "<< /Filter /Standard /V 1 /R 2 /Length 40 /O <" + security->o.toHex() + "> /U <"
                           + security->u.toHex() + "> /P " + QByteArray::number(SecurityHandler::kPermissions)
                           + " >>");
    }

    return w.finish(catalog, info, encrypt, fileId);
}

bool PdfFixtureBuilder::writeTo(const QString& filePath) const
{
    return writeBytes(filePath, build());
}

PdfFixtureBuilder PdfFixtureBuilder::sampleBook(int pages)
{
    PdfFixtureBuilder b;
    b.setTitle(QStringLiteral("Sample Book"));
    b.setAuthor(QStringLiteral("FlipX Tests"));
    for (int i = 0; i < pages; ++i) {
        QStringList lines;
        lines << QStringLiteral("Page %1").arg(i + 1);
        lines << QStringLiteral("The quick brown fox jumps over the lazy dog.");
        lines << QStringLiteral("Reading a book one page at a time is calm.");
        if (i == 2) {
            lines << QStringLiteral("There is a needle hidden in this haystack.");
            lines << QStringLiteral("Another needle appears on the same page.");
        } else if (i == 4) {
            lines << QStringLiteral("Needle with a capital letter lives here.");
        }
        lines << QStringLiteral("End of page %1.").arg(i + 1);
        b.addTextPage(lines);
    }
    return b;
}

// ---------------------------------------------------------------------------
// Broken files
// ---------------------------------------------------------------------------

namespace PdfFixtures {

bool writeGarbage(const QString& filePath)
{
    QRandomGenerator rng(0xF11Fu); // deterministic
    QByteArray data(4096, Qt::Uninitialized);
    for (qsizetype i = 0; i < data.size(); ++i) {
        const char c = char(rng.bounded(256));
        data[i] = (c == '%') ? '#' : c; // no accidental "%PDF" marker
    }
    return writeBytes(filePath, data);
}

bool writeTruncated(const QString& filePath)
{
    const QByteArray full = PdfFixtureBuilder::sampleBook(6).build();
    // Cut inside the first content stream: header, catalog and page tree
    // survive, but no page object, xref table or trailer does.
    const qsizetype streamPos = full.indexOf("stream\n");
    const qsizetype cut = streamPos > 0 ? streamPos + 20 : full.size() / 2;
    return writeBytes(filePath, full.left(cut));
}

bool writeEmpty(const QString& filePath)
{
    return writeBytes(filePath, QByteArray());
}

bool writeHeaderOnly(const QString& filePath)
{
    return writeBytes(filePath, QByteArrayLiteral("%PDF-1.7\n"));
}

} // namespace PdfFixtures
