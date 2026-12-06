#pragma once

#include <QByteArray>
#include <QList>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QStringList>

// Writes small, standards-conforming PDF files for tests, so the repository
// needs no binary fixtures. Supports exactly what the tests exercise:
//   * pages of arbitrary size with lines of text in the standard Helvetica
//     font (WinAnsi, ASCII text only), so PDFium can extract and search it;
//   * an optional /Rotate per page;
//   * the document information dictionary (Title, Author, Subject, Creator);
//   * a nested outline (bookmarks) with page destinations;
//   * link annotations: internal (GoTo page) and external (URI);
//   * the Standard Security Handler, revision 2 (RC4 40-bit) with a user
//     password and an owner password, encrypting all strings and streams.
//
// Coordinates for links are in PDF points from the page's bottom-left.
class PdfFixtureBuilder {
public:
    struct Link {
        QRectF rect;          // PDF user space (points, origin bottom-left)
        int targetPage = -1;  // >= 0: internal GoTo
        QString uri;          // non-empty: external URI action
    };
    struct Page {
        QSizeF size{612, 792};
        QStringList lines;    // drawn top-down at 12 pt, 72 pt margins
        int rotate = 0;       // degrees: 0, 90, 180, 270
        QList<Link> links;
    };
    struct OutlineEntry {
        QString title;
        int page = 0;
        QList<OutlineEntry> children;
    };

    PdfFixtureBuilder& addPage(const Page& page);
    // Convenience: page of default size containing the given lines.
    PdfFixtureBuilder& addTextPage(const QStringList& lines, QSizeF size = {612, 792});
    PdfFixtureBuilder& setTitle(const QString& title);
    PdfFixtureBuilder& setAuthor(const QString& author);
    PdfFixtureBuilder& setSubject(const QString& subject);
    PdfFixtureBuilder& setCreator(const QString& creator);
    PdfFixtureBuilder& setOutline(const QList<OutlineEntry>& entries);
    // Enables RC4-40 encryption. An empty user password means the document
    // opens without a password (but is still encrypted).
    PdfFixtureBuilder& setEncryption(const QString& userPassword, const QString& ownerPassword);

    QByteArray build() const;
    bool writeTo(const QString& filePath) const;

    int pageCount() const { return int(m_pages.size()); }

    // A typical multi-page "book" used by many tests: `pages` pages, page i
    // contains "Page <i+1>" and a few sentences; page 2 (index) contains the
    // word "needle" twice, page 4 once ("Needle" capitalised).
    static PdfFixtureBuilder sampleBook(int pages = 6);

private:
    QList<Page> m_pages;
    QString m_title, m_author, m_subject, m_creator;
    QList<OutlineEntry> m_outline;
    bool m_encrypt = false;
    QString m_userPassword, m_ownerPassword;
};

// Writes junk / truncated / empty files for negative tests.
namespace PdfFixtures {
bool writeGarbage(const QString& filePath);         // random-looking bytes, no header
bool writeTruncated(const QString& filePath);       // valid header, cut mid-way
bool writeEmpty(const QString& filePath);           // 0 bytes
bool writeHeaderOnly(const QString& filePath);      // "%PDF-1.7" and nothing else
} // namespace PdfFixtures
