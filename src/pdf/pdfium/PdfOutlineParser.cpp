#include "pdf/pdfium/PdfOutlineParser.h"

#include "core/Logger.h"

#include <QByteArray>
#include <QUtf8StringView>

#include <unordered_set>
#include <vector>

namespace flipx::pdfium {

namespace {

constexpr unsigned long kMaxTitleBytes = 64 * 1024;
constexpr unsigned long kMaxUriBytes = 16 * 1024;

struct ParseState {
    FPDF_DOCUMENT document = nullptr;
    int pageCount = 0;
    int nodes = 0;
    bool truncated = false;
    std::unordered_set<FPDF_BOOKMARK> visited;
};

QString bookmarkTitle(FPDF_BOOKMARK bookmark)
{
    const unsigned long bytes = FPDFBookmark_GetTitle(bookmark, nullptr, 0);
    if (bytes <= 2 || bytes > kMaxTitleBytes)
        return {};
    std::vector<char16_t> buffer(bytes / 2 + 1, u'\0');
    const unsigned long got = FPDFBookmark_GetTitle(bookmark, buffer.data(), static_cast<unsigned long>(buffer.size() * 2));
    if (got != bytes)
        return {};
    qsizetype units = qsizetype(bytes / 2);
    while (units > 0 && buffer[size_t(units) - 1] == u'\0')
        --units;
    QString title = QString::fromUtf16(buffer.data(), units).simplified();
    if (title.size() > PdfOutlineParser::kMaxTitleLength)
        title.truncate(PdfOutlineParser::kMaxTitleLength);
    return title;
}

int bookmarkPage(ParseState& st, FPDF_BOOKMARK bookmark)
{
    // The action is checked first: FPDFBookmark_GetDest falls back to the
    // action's /D, which for a remote GoToR names a page of ANOTHER file.
    if (FPDF_ACTION action = FPDFBookmark_GetAction(bookmark))
        return PdfOutlineParser::gotoActionPage(st.document, action, st.pageCount);
    if (FPDF_DEST dest = FPDFBookmark_GetDest(st.document, bookmark))
        return PdfOutlineParser::destinationPage(st.document, dest, st.pageCount);
    return -1;
}

void parseChildren(ParseState& st, FPDF_BOOKMARK parent, int depth, std::vector<PdfOutlineItem>& out)
{
    if (depth >= PdfOutlineParser::kMaxDepth) {
        if (FPDFBookmark_GetFirstChild(st.document, parent))
            st.truncated = true;
        return;
    }
    FPDF_BOOKMARK bookmark = FPDFBookmark_GetFirstChild(st.document, parent);
    while (bookmark) {
        if (st.nodes >= PdfOutlineParser::kMaxNodes) {
            st.truncated = true;
            return;
        }
        if (!st.visited.insert(bookmark).second) {
            qCWarning(lcPdf) << "Outline contains a cycle; cutting it";
            return;
        }
        ++st.nodes;

        PdfOutlineItem item;
        item.title = bookmarkTitle(bookmark);
        item.page = bookmarkPage(st, bookmark);
        parseChildren(st, bookmark, depth + 1, item.children);
        out.push_back(std::move(item));

        bookmark = FPDFBookmark_GetNextSibling(st.document, bookmark);
    }
}

} // namespace

std::vector<PdfOutlineItem> PdfOutlineParser::parse(FPDF_DOCUMENT document)
{
    std::vector<PdfOutlineItem> roots;
    if (!document)
        return roots;
    ParseState st;
    st.document = document;
    st.pageCount = FPDF_GetPageCount(document);
    parseChildren(st, nullptr, 0, roots);
    if (st.truncated)
        qCWarning(lcPdf) << "Outline truncated (limits: depth" << kMaxDepth << ", nodes" << kMaxNodes << ")";
    return roots;
}

int PdfOutlineParser::destinationPage(FPDF_DOCUMENT document, FPDF_DEST dest, int pageCount)
{
    if (!document || !dest)
        return -1;
    const int index = FPDFDest_GetDestPageIndex(document, dest);
    return (index >= 0 && index < pageCount) ? index : -1;
}

int PdfOutlineParser::gotoActionPage(FPDF_DOCUMENT document, FPDF_ACTION action, int pageCount)
{
    if (!document || !action || FPDFAction_GetType(action) != PDFACTION_GOTO)
        return -1;
    return destinationPage(document, FPDFAction_GetDest(document, action), pageCount);
}

QString PdfOutlineParser::uriActionTarget(FPDF_DOCUMENT document, FPDF_ACTION action)
{
    if (!document || !action || FPDFAction_GetType(action) != PDFACTION_URI)
        return {};
    const unsigned long bytes = FPDFAction_GetURIPath(document, action, nullptr, 0);
    if (bytes <= 1 || bytes > kMaxUriBytes)
        return {};
    QByteArray buffer(qsizetype(bytes), '\0');
    if (FPDFAction_GetURIPath(document, action, buffer.data(), bytes) != bytes)
        return {};
    buffer.truncate(buffer.indexOf('\0') >= 0 ? buffer.indexOf('\0') : buffer.size());
    // The buffer may contain badly encoded data: accept UTF-8, else Latin-1.
    QString uri = QUtf8StringView(buffer).isValidUtf8() ? QString::fromUtf8(buffer) : QString::fromLatin1(buffer);
    uri = uri.trimmed();
    for (const QChar c : std::as_const(uri)) {
        if (c.category() == QChar::Other_Control)
            return {}; // reject control characters outright
    }
    return uri;
}

} // namespace flipx::pdfium
