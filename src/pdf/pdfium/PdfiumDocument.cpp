#include "pdf/pdfium/PdfiumDocument.h"

#include "core/Logger.h"
#include "pdf/pdfium/PdfOutlineParser.h"
#include "pdf/pdfium/PdfPageGeometry.h"
#include "pdf/pdfium/PdfTextExtractor.h"

#include <fpdf_doc.h>
#include <fpdf_edit.h>
#include <fpdf_progressive.h>

#include <QDate>
#include <QFileInfo>
#include <QTime>
#include <QTimeZone>

#include <algorithm>
#include <climits>
#include <cmath>
#include <limits>

namespace flipx::pdfium {

namespace {

constexpr unsigned long kMaxMetaBytes = 64 * 1024;
constexpr QSizeF kFallbackPageSize{612.0, 792.0}; // US Letter, used for broken page boxes
constexpr double kMaxPageSidePoints = 14400.0 * 75.0; // PDF max user units * generous UserUnit

QString describePdfiumError(unsigned long code)
{
    switch (code) {
    case FPDF_ERR_SUCCESS: return QStringLiteral("no error");
    case FPDF_ERR_UNKNOWN: return QStringLiteral("unknown error");
    case FPDF_ERR_FILE: return QStringLiteral("file could not be read");
    case FPDF_ERR_FORMAT: return QStringLiteral("not a PDF file or corrupted");
    case FPDF_ERR_PASSWORD: return QStringLiteral("password required or incorrect");
    case FPDF_ERR_SECURITY: return QStringLiteral("unsupported security handler");
    case FPDF_ERR_PAGE: return QStringLiteral("page not found or content error");
    default: return QStringLiteral("error %1").arg(code);
    }
}

FPDF_BOOL needToPauseNow(IFSDK_PAUSE* self)
{
    const auto* token = static_cast<const CancellationToken*>(self->user);
    return (token && token->isCancelled()) ? 1 : 0;
}

struct BitmapDeleter {
    void operator()(std::remove_pointer_t<FPDF_BITMAP>* bitmap) const
    {
        if (bitmap)
            FPDFBitmap_Destroy(bitmap);
    }
};
using BitmapHandle = std::unique_ptr<std::remove_pointer_t<FPDF_BITMAP>, BitmapDeleter>;

Error indexError(int index, int count)
{
    return {ErrorCode::OutOfRange, QStringLiteral("Page index %1 is out of range (document has %2 pages)").arg(index).arg(count)};
}

} // namespace

// ---------------------------------------------------------------------------
// Opening
// ---------------------------------------------------------------------------

PdfiumDocument::PdfiumDocument(QString filePath)
    : m_filePath(std::move(filePath)), m_file(m_filePath)
{
}

Result<PdfDocumentPtr> PdfiumDocument::open(const QString& filePath, const QString& password)
{
    if (filePath.isEmpty())
        return Error{ErrorCode::FileNotFound, QStringLiteral("No file path given")};

    const QFileInfo info(filePath);
    if (!info.exists())
        return Error{ErrorCode::FileNotFound, QStringLiteral("File not found: %1").arg(filePath)};
    if (info.isDir())
        return Error{ErrorCode::FileUnreadable, QStringLiteral("Path is a directory, not a PDF file: %1").arg(filePath)};
    if (!info.isFile() || !info.isReadable())
        return Error{ErrorCode::FileUnreadable, QStringLiteral("File is not readable: %1").arg(filePath)};

    std::shared_ptr<PdfiumDocument> doc(new PdfiumDocument(info.absoluteFilePath()));
    // Unbuffered: PDFium does its own buffering, avoid a second copy.
    if (!doc->m_file.open(QIODevice::ReadOnly | QIODevice::Unbuffered))
        return Error{ErrorCode::FileUnreadable,
                     QStringLiteral("Cannot open %1: %2").arg(filePath, doc->m_file.errorString())};

    const qint64 size = doc->m_file.size();
    if (size <= 0)
        return Error{ErrorCode::InvalidFormat, QStringLiteral("File is empty: %1").arg(filePath)};
    if (static_cast<quint64>(size) > std::numeric_limits<unsigned long>::max())
        return Error{ErrorCode::FileUnreadable,
                     QStringLiteral("File is too large for the PDF engine (%1 bytes): %2").arg(size).arg(filePath)};

    // PDFium requires "%PDF" within the first 1024 bytes; check it ourselves
    // so random files never reach the parser.
    {
        const QByteArray head = doc->m_file.read(1024);
        if (!head.contains("%PDF-"))
            return Error{ErrorCode::InvalidFormat, QStringLiteral("Not a PDF file (no %PDF header): %1").arg(filePath)};
    }

    doc->m_access.m_FileLen = static_cast<unsigned long>(size);
    doc->m_access.m_GetBlock = &PdfiumDocument::getBlock;
    doc->m_access.m_Param = &doc->m_file;

    // Only files that passed the cheap checks above initialise PDFium.
    doc->m_library = PdfiumLibrary::acquire();
    {
        PdfiumLock lock;
        if (auto loaded = doc->load(password); !loaded.ok())
            return loaded.error(); // doc destructor closes everything (takes the lock itself)
    }
    doc->m_metadata.fileSize = size;
    qCInfo(lcPdf).noquote() << "Opened" << filePath << "pages:" << doc->pageCount()
                            << "encrypted:" << doc->m_metadata.encrypted;
    return PdfDocumentPtr(std::move(doc));
}

Result<void> PdfiumDocument::load(const QString& password)
{
    const QByteArray pw = password.toUtf8(); // PDFium tries UTF-8 and Latin-1 forms
    m_document = FPDF_LoadCustomDocument(&m_access, password.isEmpty() ? nullptr : pw.constData());
    if (!m_document) {
        const unsigned long err = FPDF_GetLastError();
        const QString detail = describePdfiumError(err);
        qCWarning(lcPdf).noquote() << "FPDF_LoadCustomDocument failed for" << m_filePath << ":" << detail;
        switch (err) {
        case FPDF_ERR_FILE:
            if (!QFileInfo::exists(m_filePath))
                return Error{ErrorCode::FileNotFound, QStringLiteral("File not found: %1").arg(m_filePath)};
            return Error{ErrorCode::FileUnreadable, QStringLiteral("Cannot read %1").arg(m_filePath)};
        case FPDF_ERR_FORMAT:
        case FPDF_ERR_PAGE:
            return Error{ErrorCode::InvalidFormat,
                         QStringLiteral("The file is not a valid PDF or is damaged: %1").arg(m_filePath)};
        case FPDF_ERR_PASSWORD:
            if (password.isEmpty())
                return Error{ErrorCode::PasswordRequired, QStringLiteral("The document is password protected")};
            return Error{ErrorCode::IncorrectPassword, QStringLiteral("The password is incorrect")};
        case FPDF_ERR_SECURITY:
            return Error{ErrorCode::UnsupportedSecurity,
                         QStringLiteral("The document uses an unsupported security handler")};
        default:
            return Error{ErrorCode::Unknown, QStringLiteral("Cannot open %1: %2").arg(m_filePath, detail)};
        }
    }

    const int count = FPDF_GetPageCount(m_document);
    if (count <= 0)
        return Error{ErrorCode::InvalidFormat, QStringLiteral("The document has no pages: %1").arg(m_filePath)};
    m_pages.resize(size_t(count));
    readPageGeometry();
    readMetadata();
    return Result<void>::success();
}

void PdfiumDocument::readPageGeometry()
{
    for (int i = 0; i < int(m_pages.size()); ++i) {
        PdfPage& p = m_pages[size_t(i)];
        p.index = i;
        // FPDF_GetPageSizeByIndexF builds a lightweight CPDF_Page (no content
        // parsing) whose size already includes the page's /Rotate, i.e. it is
        // the displayed size (verified by PdfDocumentTest.RotatedPageSize).
        FS_SIZEF size{};
        if (FPDF_GetPageSizeByIndexF(m_document, i, &size) && std::isfinite(size.width)
            && std::isfinite(size.height) && size.width > 0.0f && size.height > 0.0f) {
            p.sizePoints = QSizeF(std::min<double>(size.width, kMaxPageSidePoints),
                                  std::min<double>(size.height, kMaxPageSidePoints));
        } else {
            qCWarning(lcPdf) << "Invalid page box on page" << i << "- using fallback size";
            p.sizePoints = kFallbackPageSize;
        }
        p.intrinsicRotation = 0; // filled in below
    }

    // The page's own /Rotate is only reachable through a loaded page, and
    // FPDF_LoadPage parses the content stream. Measured cost: ~0.1 ms per
    // ordinary text page (1500 pages: ~180 ms), proportional to content size
    // (~9 ms for a 320 KB vector page). There is no cheaper public PDFium API
    // for /Rotate; PdfPage::intrinsicRotation must be exact, so we pay it once.
    // The first pages stay in the LRU: they are the ones rendered right after
    // opening, so their content is not parsed twice.
    for (int i = 0; i < int(m_pages.size()); ++i) {
        FPDF_PAGE page = FPDF_LoadPage(m_document, i);
        if (!page) {
            qCWarning(lcPdf) << "Page" << i << "could not be loaded at open; assuming no /Rotate";
            continue;
        }
        const int rotation = FPDFPage_GetRotation(page);
        m_pages[size_t(i)].intrinsicRotation = rotation >= 0 ? (rotation & 3) : 0;
        if (i < kPageCacheSize) {
            CachedPage entry;
            entry.index = i;
            entry.page = page;
            entry.lastUse = ++m_useCounter;
            m_cache.push_back(entry);
        } else {
            FPDF_ClosePage(page);
        }
    }
}

QString PdfiumDocument::metaText(const char* tag) const
{
    const unsigned long bytes = FPDF_GetMetaText(m_document, tag, nullptr, 0);
    if (bytes <= 2 || bytes > kMaxMetaBytes)
        return {};
    std::vector<char16_t> buffer(bytes / 2 + 1, u'\0');
    if (FPDF_GetMetaText(m_document, tag, buffer.data(), static_cast<unsigned long>(buffer.size() * 2)) != bytes)
        return {};
    qsizetype units = qsizetype(bytes / 2);
    while (units > 0 && buffer[size_t(units) - 1] == u'\0')
        --units;
    return QString::fromUtf16(buffer.data(), units).trimmed();
}

void PdfiumDocument::readMetadata()
{
    PdfMetadata& m = m_metadata;
    m.title = metaText("Title");
    m.author = metaText("Author");
    m.subject = metaText("Subject");
    m.keywords = metaText("Keywords");
    m.creator = metaText("Creator");
    m.producer = metaText("Producer");
    m.creationDate = parsePdfDate(metaText("CreationDate"));
    m.modificationDate = parsePdfDate(metaText("ModDate"));
    m.pageCount = int(m_pages.size());
    int version = 0;
    m.pdfVersion = FPDF_GetFileVersion(m_document, &version) ? version : 0;
    m.encrypted = FPDF_GetSecurityHandlerRevision(m_document) != -1;
}

int PdfiumDocument::getBlock(void* param, unsigned long position, unsigned char* buffer, unsigned long size)
{
    // Called by PDFium, i.e. always with the engine lock held, so the QFile
    // is never accessed concurrently.
    auto* file = static_cast<QFile*>(param);
    if (!file || !buffer || !file->seek(qint64(position)))
        return 0;
    qint64 remaining = qint64(size);
    auto* out = reinterpret_cast<char*>(buffer);
    while (remaining > 0) {
        const qint64 got = file->read(out, remaining);
        if (got <= 0)
            return 0; // short read: file truncated/changed after opening
        out += got;
        remaining -= got;
    }
    return 1;
}

PdfiumDocument::~PdfiumDocument()
{
    if (m_library) { // never reached PDFium otherwise: nothing to close
        PdfiumLock lock;
        closeAllCachedPages();
        if (m_document) {
            FPDF_CloseDocument(m_document);
            m_document = nullptr;
        }
    }
    m_file.close();
    // m_library is released after this body (declared first => destroyed last).
}

// ---------------------------------------------------------------------------
// Page cache (lock held)
// ---------------------------------------------------------------------------

PdfiumDocument::CachedPage* PdfiumDocument::cachedPage(int index)
{
    if (!m_document || !validIndex(index))
        return nullptr;
    for (CachedPage& e : m_cache) {
        if (e.index == index) {
            e.lastUse = ++m_useCounter;
            return &e;
        }
    }
    FPDF_PAGE page = FPDF_LoadPage(m_document, index);
    if (!page) {
        qCWarning(lcPdf) << "FPDF_LoadPage failed for page" << index << ":" << describePdfiumError(FPDF_GetLastError());
        return nullptr;
    }
    if (int(m_cache.size()) >= kPageCacheSize) {
        auto lru = std::min_element(m_cache.begin(), m_cache.end(),
                                    [](const CachedPage& a, const CachedPage& b) { return a.lastUse < b.lastUse; });
        closeCachedPage(*lru);
        m_cache.erase(lru);
    }
    CachedPage entry;
    entry.index = index;
    entry.page = page;
    entry.lastUse = ++m_useCounter;
    m_cache.push_back(entry);
    return &m_cache.back();
}

FPDF_TEXTPAGE PdfiumDocument::cachedTextPage(int index)
{
    CachedPage* entry = cachedPage(index);
    if (!entry)
        return nullptr;
    if (!entry->text) {
        entry->text = FPDFText_LoadPage(entry->page);
        if (!entry->text)
            qCWarning(lcPdf) << "FPDFText_LoadPage failed for page" << index;
    }
    return entry->text;
}

void PdfiumDocument::closeCachedPage(CachedPage& entry)
{
    if (entry.text) {
        FPDFText_ClosePage(entry.text);
        entry.text = nullptr;
    }
    if (entry.page) {
        FPDF_ClosePage(entry.page);
        entry.page = nullptr;
    }
}

void PdfiumDocument::closeAllCachedPages()
{
    for (CachedPage& e : m_cache)
        closeCachedPage(e);
    m_cache.clear();
}

// ---------------------------------------------------------------------------
// Geometry / rendering
// ---------------------------------------------------------------------------

PdfPage PdfiumDocument::page(int index) const
{
    if (!validIndex(index)) {
        qCWarning(lcPdf) << "page(): index out of range" << index;
        PdfPage invalid;
        invalid.sizePoints = kFallbackPageSize;
        return invalid;
    }
    return m_pages[size_t(index)];
}

Result<QImage> PdfiumDocument::renderPage(int index, const RenderOptions& options, const CancellationToken& token)
{
    if (!validIndex(index))
        return indexError(index, pageCount());
    const QSize px = options.pixelSize;
    if (px.width() <= 0 || px.height() <= 0)
        return Error{ErrorCode::RenderFailed, QStringLiteral("Invalid render size %1x%2").arg(px.width()).arg(px.height())};
    if (px.width() > kMaxRenderSide || px.height() > kMaxRenderSide
        || qint64(px.width()) * qint64(px.height()) > kMaxRenderPixels) {
        return Error{ErrorCode::RenderFailed,
                     QStringLiteral("Render size %1x%2 exceeds the limit").arg(px.width()).arg(px.height())};
    }
    if (token.isCancelled())
        return Error{ErrorCode::Cancelled, QStringLiteral("Rendering cancelled")};

    // Allocate and clear outside the lock: this work overlaps with other
    // threads' PDFium calls. Format_ARGB32 is BGRA in memory on little-endian
    // machines, which is exactly FPDFBitmap_BGRA, so PDFium renders in place.
    QImage image(px, QImage::Format_ARGB32);
    if (image.isNull())
        return Error{ErrorCode::RenderFailed, QStringLiteral("Out of memory allocating a %1x%2 image").arg(px.width()).arg(px.height())};
    static_assert(Q_BYTE_ORDER == Q_LITTLE_ENDIAN, "FPDFBitmap_BGRA matches QImage::Format_ARGB32 only on little-endian");
    image.fill(options.background);

    int flags = FPDF_NO_NATIVETEXT;
    if (options.annotations)
        flags |= FPDF_ANNOT;
    if (options.lcdText)
        flags |= FPDF_LCD_TEXT;
    if (options.grayscale)
        flags |= FPDF_GRAYSCALE;
    const int rotate = PageGeometry::normalizeRotation(options.viewRotation);

    int status = FPDF_RENDER_FAILED;
    bool cancelled = false;
    {
        PdfiumLock lock;
        if (token.isCancelled())
            return Error{ErrorCode::Cancelled, QStringLiteral("Rendering cancelled")};
        CachedPage* entry = cachedPage(index);
        if (!entry)
            return Error{ErrorCode::RenderFailed, QStringLiteral("Page %1 could not be loaded").arg(index + 1)};

        BitmapHandle bitmap(FPDFBitmap_CreateEx(px.width(), px.height(), FPDFBitmap_BGRA, image.bits(),
                                                int(image.bytesPerLine())));
        if (!bitmap)
            return Error{ErrorCode::RenderFailed, QStringLiteral("Could not create the render bitmap")};

        CancellationToken pauseToken = token; // shares the flag; non-const for the C API
        IFSDK_PAUSE pause{};
        pause.version = 1;
        pause.NeedToPauseNow = &needToPauseNow;
        pause.user = &pauseToken;

        status = FPDF_RenderPageBitmap_Start(bitmap.get(), entry->page, 0, 0, px.width(), px.height(), rotate,
                                             flags, &pause);
        while (status == FPDF_RENDER_TOBECONTINUED) {
            if (token.isCancelled()) {
                cancelled = true;
                break;
            }
            status = FPDF_RenderPage_Continue(entry->page, &pause);
        }
        FPDF_RenderPage_Close(entry->page);
    }

    if (cancelled || token.isCancelled())
        return Error{ErrorCode::Cancelled, QStringLiteral("Rendering cancelled")};
    if (status != FPDF_RENDER_DONE)
        return Error{ErrorCode::RenderFailed, QStringLiteral("PDFium failed to render page %1").arg(index + 1)};

    // Straight -> premultiplied alpha. With an opaque background every pixel
    // is opaque, so both encodings are identical and no conversion is needed.
    if (options.background.alpha() == 255) {
        if (!image.reinterpretAsFormat(QImage::Format_ARGB32_Premultiplied))
            image.convertTo(QImage::Format_ARGB32_Premultiplied);
    } else {
        image.convertTo(QImage::Format_ARGB32_Premultiplied);
    }
    return image;
}

// ---------------------------------------------------------------------------
// Outline / links
// ---------------------------------------------------------------------------

std::vector<PdfOutlineItem> PdfiumDocument::outline()
{
    PdfiumLock lock;
    if (!m_outline)
        m_outline = PdfOutlineParser::parse(m_document);
    return *m_outline;
}

QList<PdfLink> PdfiumDocument::links(int pageIndex, int viewRotation)
{
    QList<PdfLink> result;
    if (!validIndex(pageIndex))
        return result;
    PdfiumLock lock;
    CachedPage* entry = cachedPage(pageIndex);
    if (!entry)
        return result;
    const PageGeometry geometry(entry->page, viewRotation);
    if (!geometry.isValid())
        return result;

    int position = 0;
    FPDF_LINK link = nullptr;
    int guard = 0;
    while (guard++ < kMaxLinksPerPage && FPDFLink_Enumerate(entry->page, &position, &link)) {
        if (!link)
            continue;
        FS_RECTF r{};
        if (!FPDFLink_GetAnnotRect(link, &r))
            continue;
        const QRectF rect = geometry.toNormalized(r.left, r.top, r.right, r.bottom);
        if (rect.isNull() || rect.isEmpty())
            continue;

        PdfLink out;
        out.rect = rect;
        // The action is checked first: FPDFLink_GetDest falls back to the
        // action's /D, which for a remote GoToR names a page of ANOTHER file.
        if (FPDF_ACTION action = FPDFLink_GetAction(link)) {
            switch (FPDFAction_GetType(action)) {
            case PDFACTION_GOTO:
                out.kind = PdfLink::Kind::Internal;
                out.targetPage = PdfOutlineParser::gotoActionPage(m_document, action, pageCount());
                if (out.targetPage < 0)
                    continue;
                break;
            case PDFACTION_URI:
                out.kind = PdfLink::Kind::External;
                out.uri = PdfOutlineParser::uriActionTarget(m_document, action);
                if (out.uri.isEmpty())
                    continue;
                break;
            default:
                continue; // Launch, remote GoTo, embedded GoTo, JavaScript...: ignored (security)
            }
        } else if (FPDF_DEST dest = FPDFLink_GetDest(m_document, link)) {
            out.kind = PdfLink::Kind::Internal;
            out.targetPage = PdfOutlineParser::destinationPage(m_document, dest, pageCount());
            if (out.targetPage < 0)
                continue;
        } else {
            continue;
        }
        result.append(out);
    }
    return result;
}

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------

int PdfiumDocument::charCount(int pageIndex)
{
    if (!validIndex(pageIndex))
        return 0;
    PdfiumLock lock;
    FPDF_TEXTPAGE text = cachedTextPage(pageIndex);
    return text ? PdfTextExtractor(text, PageGeometry()).charCount() : 0;
}

QString PdfiumDocument::pageText(int pageIndex)
{
    return text(pageIndex, 0, -1);
}

QString PdfiumDocument::text(int pageIndex, int start, int count)
{
    if (!validIndex(pageIndex))
        return {};
    PdfiumLock lock;
    FPDF_TEXTPAGE text = cachedTextPage(pageIndex);
    return text ? PdfTextExtractor(text, PageGeometry()).text(start, count) : QString();
}

int PdfiumDocument::charIndexAt(int pageIndex, QPointF normalizedPos, int viewRotation, qreal tolerance)
{
    if (!validIndex(pageIndex) || !std::isfinite(normalizedPos.x()) || !std::isfinite(normalizedPos.y()))
        return -1;
    PdfiumLock lock;
    FPDF_TEXTPAGE text = cachedTextPage(pageIndex);
    if (!text)
        return -1;
    const PageGeometry geometry(cachedPage(pageIndex)->page, viewRotation);
    return PdfTextExtractor(text, geometry).charIndexAt(normalizedPos, tolerance);
}

QList<QRectF> PdfiumDocument::textRects(int pageIndex, int start, int count, int viewRotation)
{
    if (!validIndex(pageIndex))
        return {};
    PdfiumLock lock;
    FPDF_TEXTPAGE text = cachedTextPage(pageIndex);
    if (!text)
        return {};
    const PageGeometry geometry(cachedPage(pageIndex)->page, viewRotation);
    return PdfTextExtractor(text, geometry).rects(start, count);
}

QList<PdfSearchHit> PdfiumDocument::findInPage(int pageIndex, const QString& query, SearchFlags flags,
                                               int viewRotation)
{
    if (!validIndex(pageIndex) || query.trimmed().isEmpty())
        return {};
    PdfiumLock lock;
    FPDF_TEXTPAGE text = cachedTextPage(pageIndex);
    if (!text)
        return {};
    const PageGeometry geometry(cachedPage(pageIndex)->page, viewRotation);
    return PdfTextExtractor(text, geometry).find(pageIndex, query, flags);
}

// ---------------------------------------------------------------------------
// PDF dates
// ---------------------------------------------------------------------------

QDateTime parsePdfDate(const QString& value)
{
    QString s = value.trimmed();
    if (s.startsWith(QLatin1String("D:")))
        s = s.mid(2);
    qsizetype pos = 0;

    // Reads exactly `len` digits at pos; returns -1 if not available.
    const auto digits = [&](int len) -> int {
        if (pos + len > s.size())
            return -1;
        int v = 0;
        for (int i = 0; i < len; ++i) {
            const QChar c = s.at(pos + i);
            if (!c.isDigit() || c.unicode() > '9')
                return -1;
            v = v * 10 + (c.unicode() - '0');
        }
        pos += len;
        return v;
    };

    const int year = digits(4);
    if (year < 0)
        return {};
    int month = 1, day = 1, hour = 0, minute = 0, second = 0;
    if (const int v = digits(2); v >= 0) {
        month = v;
        if (const int d = digits(2); d >= 0) {
            day = d;
            if (const int h = digits(2); h >= 0) {
                hour = h;
                if (const int mi = digits(2); mi >= 0) {
                    minute = mi;
                    if (const int se = digits(2); se >= 0)
                        second = se;
                }
            }
        }
    }
    const QDate date(year, month, day);
    const QTime time(hour, minute, second);
    if (!date.isValid() || !time.isValid())
        return {};

    if (pos < s.size()) {
        const QChar o = s.at(pos++);
        if (o == QLatin1Char('Z'))
            return QDateTime(date, time, QTimeZone::UTC);
        if (o == QLatin1Char('+') || o == QLatin1Char('-')) {
            const int tzh = digits(2);
            if (tzh < 0 || tzh > 23)
                return QDateTime(date, time); // malformed offset: treat as local time
            if (pos < s.size() && s.at(pos) == QLatin1Char('\''))
                ++pos;
            int tzm = digits(2);
            if (tzm < 0 || tzm > 59)
                tzm = 0;
            const int offset = (tzh * 3600 + tzm * 60) * (o == QLatin1Char('-') ? -1 : 1);
            return QDateTime(date, time, QTimeZone::fromSecondsAheadOfUtc(offset));
        }
    }
    // No zone information: the relationship to UTC is unknown; use local time.
    return QDateTime(date, time);
}

} // namespace flipx::pdfium
