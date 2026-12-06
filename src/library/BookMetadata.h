#pragma once

#include "pdf/PdfTypes.h"
#include "storage/Repositories.h"

#include <QString>

namespace flipx {

// Display metadata of a library book, derived from the PDF and the file.
struct BookMetadata {
    QString title;
    QString author;
    int pageCount = 0;
    qint64 fileSize = 0;
    bool encrypted = false;

    // Uses PDF Title/Author when present and meaningful; otherwise derives a
    // title from the file name ("my_great-book.pdf" -> "My Great Book").
    // Rejects junk titles such as "untitled", "Microsoft Word - x.doc" (the
    // prefix is stripped), or titles that are just the file name.
    static BookMetadata fromPdf(const PdfMetadata& pdf, const QString& filePath);
    static QString titleFromFileName(const QString& filePath);
};

// Content fingerprint used to recognise a file after it was moved/renamed:
// SHA-1 over (file size as 8 LE bytes + first 64 KiB + last 64 KiB), hex.
// Empty string if the file cannot be read.
QString fingerprintFile(const QString& filePath);

} // namespace flipx
