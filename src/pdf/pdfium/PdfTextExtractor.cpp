#include "pdf/pdfium/PdfTextExtractor.h"

#include "core/Logger.h"

#include <algorithm>
#include <memory>
#include <vector>

namespace flipx::pdfium {

namespace {

constexpr int kMaxRects = 100000;

struct SearchHandleCloser {
    void operator()(void* h) const
    {
        if (h)
            FPDFText_FindClose(static_cast<FPDF_SCHHANDLE>(h));
    }
};
using SearchHandle = std::unique_ptr<std::remove_pointer_t<FPDF_SCHHANDLE>, SearchHandleCloser>;

} // namespace

PdfTextExtractor::PdfTextExtractor(FPDF_TEXTPAGE textPage, const PageGeometry& geometry)
    : m_text(textPage), m_geometry(geometry)
{
}

int PdfTextExtractor::charCount() const
{
    if (!m_text)
        return 0;
    return std::max(0, FPDFText_CountChars(m_text));
}

QString PdfTextExtractor::text(int start, int count) const
{
    const int n = charCount();
    if (n <= 0 || start >= n)
        return {};
    start = std::max(0, start);
    const int available = n - start;
    const int len = (count < 0) ? available : std::min(count, available);
    if (len <= 0)
        return {};

    // PDFium needs room for `len` UTF-16 units plus the terminator.
    std::vector<unsigned short> buffer(size_t(len) + 1, 0);
    const int written = FPDFText_GetText(m_text, start, len, buffer.data());
    if (written <= 0)
        return {};
    int units = std::min(written, len + 1);
    // `written` includes the terminating NUL.
    if (units > 0 && buffer[size_t(units) - 1] == 0)
        --units;
    return QString::fromUtf16(reinterpret_cast<const char16_t*>(buffer.data()), units);
}

int PdfTextExtractor::charIndexAt(QPointF normalizedPos, qreal tolerance) const
{
    if (!m_text || !m_geometry.isValid())
        return -1;
    const QPointF p = m_geometry.toPage(normalizedPos);
    const QPointF tol = m_geometry.pageTolerance(tolerance);
    const int index = FPDFText_GetCharIndexAtPos(m_text, p.x(), p.y(), tol.x(), tol.y());
    return index >= 0 ? index : -1;
}

QList<QRectF> PdfTextExtractor::rects(int start, int count) const
{
    QList<QRectF> result;
    const int n = charCount();
    if (n <= 0 || count == 0 || start >= n || !m_geometry.isValid())
        return result;
    start = std::max(0, start);
    const int len = (count < 0) ? (n - start) : std::min(count, n - start);
    if (len <= 0)
        return result;

    const int rectCount = std::min(FPDFText_CountRects(m_text, start, len), kMaxRects);
    result.reserve(std::max(0, rectCount));
    for (int i = 0; i < rectCount; ++i) {
        double left = 0, top = 0, right = 0, bottom = 0;
        if (!FPDFText_GetRect(m_text, i, &left, &top, &right, &bottom))
            continue;
        const QRectF r = m_geometry.toNormalized(left, top, right, bottom);
        if (!r.isNull() && r.width() >= 0 && r.height() >= 0)
            result.append(r);
    }
    return mergeLineRects(result, m_geometry.pageXAxisHorizontal());
}

QString PdfTextExtractor::context(int start, int count) const
{
    const int n = charCount();
    const int from = std::max(0, start - kContextChars);
    const int to = std::min(n, start + std::max(0, count) + kContextChars);
    if (to <= from)
        return {};
    return text(from, to - from).simplified();
}

QList<PdfSearchHit> PdfTextExtractor::find(int pageIndex, const QString& query, SearchFlags flags) const
{
    QList<PdfSearchHit> hits;
    if (!m_text || query.trimmed().isEmpty() || charCount() <= 0)
        return hits;

    unsigned long pdfFlags = 0;
    if (flags.testFlag(SearchFlag::MatchCase))
        pdfFlags |= FPDF_MATCHCASE;
    if (flags.testFlag(SearchFlag::WholeWord))
        pdfFlags |= FPDF_MATCHWHOLEWORD;

    // QString::utf16() is NUL-terminated, as FPDF_WIDESTRING requires.
    const QString needle = query;
    SearchHandle handle(FPDFText_FindStart(m_text, reinterpret_cast<FPDF_WIDESTRING>(needle.utf16()), pdfFlags, 0));
    if (!handle)
        return hits;

    int lastIndex = -1;
    while (hits.size() < kMaxHitsPerPage && FPDFText_FindNext(handle.get())) {
        const int index = FPDFText_GetSchResultIndex(handle.get());
        const int count = FPDFText_GetSchCount(handle.get());
        if (index < 0 || count <= 0 || index <= lastIndex)
            break; // defensive: never loop forever on a misbehaving search
        lastIndex = index;

        PdfSearchHit hit;
        hit.page = pageIndex;
        hit.charIndex = index;
        hit.charCount = count;
        hit.context = context(index, count);
        hit.rects = rects(index, count);
        hits.append(std::move(hit));
    }
    if (hits.size() >= kMaxHitsPerPage)
        qCWarning(lcPdf) << "Search hit limit reached on page" << pageIndex;
    return hits;
}

QList<QRectF> mergeLineRects(const QList<QRectF>& rects, bool horizontalLines)
{
    QList<QRectF> merged;
    merged.reserve(rects.size());
    for (const QRectF& r : rects) {
        if (!merged.isEmpty()) {
            QRectF& last = merged.last();
            // Along-line axis (a) and cross-line axis (c).
            const double lastA0 = horizontalLines ? last.left() : last.top();
            const double lastA1 = horizontalLines ? last.right() : last.bottom();
            const double lastC0 = horizontalLines ? last.top() : last.left();
            const double lastC1 = horizontalLines ? last.bottom() : last.right();
            const double a0 = horizontalLines ? r.left() : r.top();
            const double a1 = horizontalLines ? r.right() : r.bottom();
            const double c0 = horizontalLines ? r.top() : r.left();
            const double c1 = horizontalLines ? r.bottom() : r.right();

            const double thickness = std::min(lastC1 - lastC0, c1 - c0);
            const double overlap = std::min(lastC1, c1) - std::max(lastC0, c0);
            const double gap = std::max(a0 - lastA1, lastA0 - a1);
            const double lineHeight = std::max(lastC1 - lastC0, c1 - c0);
            if (thickness > 0 && overlap >= 0.5 * thickness && gap <= lineHeight) {
                last = last.united(r);
                continue;
            }
        }
        merged.append(r);
    }
    return merged;
}

} // namespace flipx::pdfium
