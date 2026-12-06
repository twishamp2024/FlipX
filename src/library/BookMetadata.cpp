#include "BookMetadata.h"

#include "core/Logger.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QtEndian>

#include <algorithm>
#include <array>

namespace flipx {

namespace {

constexpr qint64 kFingerprintChunk = 64 * 1024;
constexpr int kMaxTitleLength = 512;

// Removes control characters (and the BOM / replacement character that broken
// encoders leave behind) and collapses whitespace.
QString sanitize(const QString& text)
{
    QString out;
    out.reserve(text.size());
    for (const QChar c : text) {
        if (c == QChar(0xFEFF) || c == QChar(QChar::ReplacementCharacter))
            continue;
        if (c.category() == QChar::Other_Control) {
            out.append(QLatin1Char(' '));
            continue;
        }
        out.append(c);
    }
    out = out.simplified();
    if (out.size() > kMaxTitleLength)
        out = out.left(kMaxTitleLength).trimmed();
    return out;
}

bool hasLetterOrDigit(const QString& s)
{
    for (const QChar c : s) {
        if (c.isLetterOrNumber())
            return true;
    }
    return false;
}

// Lower-cases and turns every separator run into one space, so that
// "My_Great-Book" and "my great book" compare equal.
QString normalizedForCompare(const QString& s)
{
    static const QRegularExpression separators(QStringLiteral("[\\s_\\-.]+"));
    QString n = s.toLower();
    n.replace(separators, QStringLiteral(" "));
    return n.trimmed();
}

const QRegularExpression& officePrefix()
{
    static const QRegularExpression re(
        QStringLiteral("^microsoft\\s+(?:office\\s+)?(?:word|powerpoint|excel|publisher|visio|onenote)\\s*"
                       "(?:[-\\x{2013}\\x{2014}:]\\s*)?"),
        QRegularExpression::CaseInsensitiveOption);
    return re;
}

const QRegularExpression& documentExtension()
{
    static const QRegularExpression re(
        QStringLiteral("\\.(?:pdf|docx?|dotx?|odt|ott|rtf|txt|pptx?|ppsx?|odp|xlsx?|ods|tex|dvi|ps|eps|"
                       "indd|qxd|qxp|pages|key|numbers|wpd|wps|md|html?|xps|epub)$"),
        QRegularExpression::CaseInsensitiveOption);
    return re;
}

bool looksLikePath(const QString& s)
{
    static const QRegularExpression re(QStringLiteral("^(?:[a-zA-Z]:[\\\\/]|\\\\\\\\|/|file:|~/)"),
                                       QRegularExpression::CaseInsensitiveOption);
    return re.match(s).hasMatch();
}

bool isJunkTitle(const QString& title)
{
    if (title.isEmpty() || !hasLetterOrDigit(title))
        return true;

    static const QSet<QString> junk = {
        QStringLiteral("untitled"),     QStringLiteral("untitled document"),
        QStringLiteral("document"),     QStringLiteral("doc"),
        QStringLiteral("unknown"),      QStringLiteral("title"),
        QStringLiteral("no title"),     QStringLiteral("notitle"),
        QStringLiteral("none"),         QStringLiteral("null"),
        QStringLiteral("n/a"),          QStringLiteral("new document"),
        QStringLiteral("blank"),        QStringLiteral("pdf"),
        QStringLiteral("print"),        QStringLiteral("default"),
        QStringLiteral("presentation"), QStringLiteral("microsoft word"),
        QStringLiteral("word document"), QStringLiteral("empty"),
        QStringLiteral("temp"),         QStringLiteral("tmp"),
        QStringLiteral("output"),       QStringLiteral("scan"),
        QStringLiteral("scanned document"),
    };
    const QString lower = title.toLower();
    if (junk.contains(lower))
        return true;

    // "Document1", "Untitled-3", "Presentation 2", "Microsoft Word - Document1".
    static const QRegularExpression numbered(
        QStringLiteral("^(?:untitled|document|doc|presentation|book|slide|new document|scan|img|image)"
                       "\\s*[-_#]?\\s*\\d+$"),
        QRegularExpression::CaseInsensitiveOption);
    if (numbered.match(lower).hasMatch())
        return true;

    return looksLikePath(title);
}

bool isJunkAuthor(const QString& author)
{
    if (author.isEmpty() || !hasLetterOrDigit(author))
        return true;
    static const QSet<QString> junk = {
        QStringLiteral("unknown"), QStringLiteral("administrator"), QStringLiteral("admin"),
        QStringLiteral("user"),    QStringLiteral("owner"),         QStringLiteral("author"),
        QStringLiteral("none"),    QStringLiteral("null"),          QStringLiteral("n/a"),
        QStringLiteral("default"), QStringLiteral("unknown author"),
    };
    return junk.contains(author.toLower());
}

// Splits one separator-free token at camelCase / acronym boundaries:
//   "myGreatBook" -> my Great Book, "HTMLParser" -> HTML Parser.
// A single leading lower-case letter is kept attached ("iPhone", "eBook").
QStringList splitCamel(const QString& token)
{
    QStringList parts;
    QString current;
    const qsizetype n = token.size();
    for (qsizetype i = 0; i < n; ++i) {
        const QChar c = token.at(i);
        if (i > 0 && !current.isEmpty()) {
            const QChar prev = token.at(i - 1);
            const bool nextIsLower = (i + 1 < n) && token.at(i + 1).isLower();
            bool boundary = false;
            if (prev.isLower() && c.isUpper()) {
                // Do not split "iPhone"/"eBook": a lone lowercase prefix letter.
                boundary = !(current.size() == 1 && parts.isEmpty());
            } else if (prev.isUpper() && c.isUpper() && nextIsLower) {
                boundary = true; // "HTMLParser": split before 'P'
            }
            if (boundary) {
                parts.append(current);
                current.clear();
            }
        }
        current.append(c);
    }
    if (!current.isEmpty())
        parts.append(current);
    return parts;
}

bool allLettersUpper(const QString& s)
{
    bool any = false;
    for (const QChar c : s) {
        if (c.isLetter()) {
            any = true;
            if (!c.isUpper())
                return false;
        }
    }
    return any;
}

bool allLettersLower(const QString& s)
{
    for (const QChar c : s) {
        if (c.isLetter() && !c.isLower())
            return false;
    }
    return true;
}

QString capitalized(const QString& word)
{
    if (word.isEmpty())
        return word;
    QString w = word;
    w[0] = w.at(0).toUpper();
    return w;
}

} // namespace

QString BookMetadata::titleFromFileName(const QString& filePath)
{
    const QFileInfo info(filePath);
    QString base = info.completeBaseName();
    if (base.isEmpty())
        base = info.fileName();
    // A second document extension left in the base ("report.doc.pdf").
    base.remove(documentExtension());
    base = sanitize(base);

    static const QRegularExpression separators(QStringLiteral("[\\s_\\-.]+"));
    const QStringList tokens = base.split(separators, Qt::SkipEmptyParts);

    QStringList words;
    for (const QString& token : tokens)
        words.append(splitCamel(token));

    if (words.isEmpty()) {
        // Nothing but separators ("___.pdf"): show the file name verbatim.
        const QString name = sanitize(info.fileName());
        return name.isEmpty() ? QStringLiteral("Untitled") : name;
    }

    // A shouting file name ("THE_ART_OF_WAR") is title-cased; a single
    // upper-case word ("NASA") is treated as an acronym and kept.
    int wordsWithLetters = 0;
    bool shouting = true;
    for (const QString& w : std::as_const(words)) {
        if (std::any_of(w.cbegin(), w.cend(), [](QChar c) { return c.isLetter(); })) {
            ++wordsWithLetters;
            if (!allLettersUpper(w))
                shouting = false;
        }
    }
    shouting = shouting && wordsWithLetters >= 2;

    static const QSet<QString> minorWords = {
        QStringLiteral("a"),  QStringLiteral("an"),  QStringLiteral("and"), QStringLiteral("as"),
        QStringLiteral("at"), QStringLiteral("but"), QStringLiteral("by"),  QStringLiteral("for"),
        QStringLiteral("in"), QStringLiteral("nor"), QStringLiteral("of"),  QStringLiteral("on"),
        QStringLiteral("or"), QStringLiteral("the"), QStringLiteral("to"),  QStringLiteral("vs"),
        QStringLiteral("via"),
    };

    QStringList result;
    result.reserve(words.size());
    const qsizetype last = words.size() - 1;
    for (qsizetype i = 0; i < words.size(); ++i) {
        QString w = words.at(i);
        if (shouting)
            w = w.toLower();
        if (allLettersLower(w)) {
            const bool isEdge = (i == 0 || i == last);
            if (!isEdge && minorWords.contains(w))
                result.append(w);
            else
                result.append(capitalized(w));
        } else {
            // Acronyms ("NASA", "PDF") and deliberate mixed case ("iPhone",
            // "McDonald") are kept as written.
            result.append(w);
        }
    }
    return result.join(QLatin1Char(' '));
}

BookMetadata BookMetadata::fromPdf(const PdfMetadata& pdf, const QString& filePath)
{
    BookMetadata meta;
    meta.pageCount = qMax(0, pdf.pageCount);
    meta.encrypted = pdf.encrypted;
    meta.fileSize = pdf.fileSize > 0 ? pdf.fileSize : QFileInfo(filePath).size();
    if (meta.fileSize < 0)
        meta.fileSize = 0;

    QString title = sanitize(pdf.title);
    // "Microsoft Word - Annual Report.docx" -> "Annual Report"
    title.remove(officePrefix());
    title = title.trimmed();
    if (!looksLikePath(title)) {
        const QString withoutExt = QString(title).remove(documentExtension()).trimmed();
        if (!withoutExt.isEmpty())
            title = withoutExt;
    }

    const QFileInfo info(filePath);
    const QString normalizedTitle = normalizedForCompare(title);
    const bool sameAsFileName = !normalizedTitle.isEmpty()
        && (normalizedTitle == normalizedForCompare(info.completeBaseName())
            || normalizedTitle == normalizedForCompare(info.fileName()));

    if (isJunkTitle(title) || sameAsFileName)
        meta.title = titleFromFileName(filePath);
    else
        meta.title = title;

    const QString author = sanitize(pdf.author);
    meta.author = isJunkAuthor(author) ? QString() : author;
    return meta;
}

QString fingerprintFile(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        qCWarning(lcLibrary) << "fingerprint: cannot open" << filePath << "-" << file.errorString();
        return {};
    }
    const qint64 size = file.size();
    if (size < 0)
        return {};

    QCryptographicHash hash(QCryptographicHash::Sha1);
    std::array<uchar, 8> sizeBytes{};
    qToLittleEndian<quint64>(quint64(size), sizeBytes.data());
    hash.addData(QByteArrayView(sizeBytes.data(), qsizetype(sizeBytes.size())));

    const qint64 headLength = qMin(size, kFingerprintChunk);
    const QByteArray head = file.read(headLength);
    if (head.size() != headLength) {
        qCWarning(lcLibrary) << "fingerprint: short read in" << filePath;
        return {};
    }
    hash.addData(head);

    const qint64 tailStart = qMax<qint64>(0, size - kFingerprintChunk);
    if (!file.seek(tailStart)) {
        qCWarning(lcLibrary) << "fingerprint: seek failed in" << filePath;
        return {};
    }
    const QByteArray tail = file.read(size - tailStart);
    if (tail.size() != size - tailStart) {
        qCWarning(lcLibrary) << "fingerprint: short read in" << filePath;
        return {};
    }
    hash.addData(tail);
    return QString::fromLatin1(hash.result().toHex());
}

} // namespace flipx
