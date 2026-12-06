#include "pdf/IPdfDocument.h"

#include "core/Logger.h"
#include "pdf/pdfium/PdfiumDocument.h"

#include <QFile>
#include <QFileInfo>

#include <exception>
#include <new>

namespace flipx {

Result<PdfDocumentPtr> PdfDocumentFactory::open(const QString& filePath, const QString& password)
{
    // PdfiumDocument::open never throws by design; the guard only turns an
    // allocation failure on a hostile file into an error instead of a crash.
    try {
        return pdfium::PdfiumDocument::open(filePath, password);
    } catch (const std::bad_alloc&) {
        qCWarning(lcPdf).noquote() << "Out of memory while opening" << filePath;
        return Error{ErrorCode::Unknown, QStringLiteral("Out of memory while opening %1").arg(filePath)};
    } catch (const std::exception& e) {
        qCWarning(lcPdf).noquote() << "Unexpected exception while opening" << filePath << ":" << e.what();
        return Error{ErrorCode::Unknown, QStringLiteral("Cannot open %1: %2").arg(filePath, QString::fromLocal8Bit(e.what()))};
    }
}

bool PdfDocumentFactory::looksLikePdf(const QString& filePath)
{
    const QFileInfo info(filePath);
    if (!info.isFile())
        return false;
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    return file.read(1024).contains("%PDF-");
}

} // namespace flipx
