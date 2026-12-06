#include "IconWriter.h"

#include <QBuffer>
#include <QPainter>
#include <QSvgRenderer>
#include <QtEndian>

namespace flipx::icongen {

namespace {

constexpr int kIconDirSize = 6;
constexpr int kIconDirEntrySize = 16;
constexpr int kBitmapInfoHeaderSize = 40;
constexpr int kSupersampleBelow = 64;
constexpr int kSupersampleFactor = 4;

void putU16(QByteArray& out, quint16 v)
{
    char b[2];
    qToLittleEndian(v, b);
    out.append(b, 2);
}

void putU32(QByteArray& out, quint32 v)
{
    char b[4];
    qToLittleEndian(v, b);
    out.append(b, 4);
}

void putI32(QByteArray& out, qint32 v)
{
    putU32(out, quint32(v));
}

quint16 readU16(const QByteArray& in, qsizetype pos)
{
    return qFromLittleEndian<quint16>(in.constData() + pos);
}

quint32 readU32(const QByteArray& in, qsizetype pos)
{
    return qFromLittleEndian<quint32>(in.constData() + pos);
}

QImage renderAt(QSvgRenderer& renderer, int pixels)
{
    QImage image(pixels, pixels, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    renderer.render(&painter, QRectF(0, 0, pixels, pixels));
    painter.end();
    return image;
}

} // namespace

QImage renderSvg(QSvgRenderer& renderer, int size)
{
    if (size <= 0)
        return {};
    QImage image;
    if (size < kSupersampleBelow) {
        const QImage big = renderAt(renderer, size * kSupersampleFactor);
        image = big.scaled(size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    } else {
        image = renderAt(renderer, size);
    }
    return image.convertToFormat(QImage::Format_ARGB32);
}

QByteArray encodePng(const QImage& image)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly))
        return {};
    if (!image.save(&buffer, "PNG"))
        return {};
    return bytes;
}

QByteArray encodeIcoDib(const QImage& source)
{
    const QImage image = source.convertToFormat(QImage::Format_ARGB32);
    const int w = image.width();
    const int h = image.height();
    const int xorStride = w * 4;
    const int maskStride = ((w + 31) / 32) * 4; // 1 bpp rows padded to 32 bits

    QByteArray out;
    out.reserve(kBitmapInfoHeaderSize + xorStride * h + maskStride * h);

    // BITMAPINFOHEADER
    putU32(out, kBitmapInfoHeaderSize);
    putI32(out, w);
    putI32(out, h * 2);                 // XOR + AND bitmaps
    putU16(out, 1);                     // planes
    putU16(out, 32);                    // bit count
    putU32(out, 0);                     // BI_RGB
    putU32(out, quint32(xorStride * h + maskStride * h));
    putI32(out, 0);                     // x pixels per metre
    putI32(out, 0);                     // y pixels per metre
    putU32(out, 0);                     // colours used
    putU32(out, 0);                     // important colours

    // XOR bitmap: bottom-up rows of B, G, R, A (straight alpha).
    for (int y = h - 1; y >= 0; --y) {
        const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            const QRgb px = line[x];
            const char bgra[4] = {char(qBlue(px)), char(qGreen(px)), char(qRed(px)), char(qAlpha(px))};
            out.append(bgra, 4);
        }
    }

    // AND mask: bottom-up, bit set = transparent.
    for (int y = h - 1; y >= 0; --y) {
        QByteArray row(maskStride, '\0');
        const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (qAlpha(line[x]) == 0)
                row[x / 8] = char(uchar(row[x / 8]) | uchar(0x80u >> (x % 8)));
        }
        out.append(row);
    }
    return out;
}

QByteArray buildIco(const QList<IcoImage>& images)
{
    QByteArray out;
    putU16(out, 0);                        // reserved
    putU16(out, 1);                        // type: icon
    putU16(out, quint16(images.size()));   // count

    quint32 offset = quint32(kIconDirSize + kIconDirEntrySize * images.size());
    for (const IcoImage& img : images) {
        const char dim = char(img.size >= 256 ? 0 : img.size); // 0 means 256
        out.append(dim);                   // width
        out.append(dim);                   // height
        out.append('\0');                  // palette colours
        out.append('\0');                  // reserved
        putU16(out, 1);                    // colour planes
        putU16(out, 32);                   // bits per pixel
        putU32(out, quint32(img.data.size()));
        putU32(out, offset);
        offset += quint32(img.data.size());
    }
    for (const IcoImage& img : images)
        out.append(img.data);
    return out;
}

bool verifyIco(const QByteArray& ico, QString* summary, QString* error)
{
    auto fail = [error](const QString& message) {
        if (error)
            *error = message;
        return false;
    };

    if (ico.size() < kIconDirSize)
        return fail(QStringLiteral("file too small for ICONDIR"));
    if (readU16(ico, 0) != 0 || readU16(ico, 2) != 1)
        return fail(QStringLiteral("bad ICONDIR reserved/type fields"));
    const int count = readU16(ico, 4);
    if (count == 0)
        return fail(QStringLiteral("icon contains no images"));
    if (ico.size() < kIconDirSize + kIconDirEntrySize * count)
        return fail(QStringLiteral("truncated ICONDIRENTRY table"));

    QStringList lines;
    for (int i = 0; i < count; ++i) {
        const qsizetype e = kIconDirSize + qsizetype(kIconDirEntrySize) * i;
        const int w = uchar(ico.at(e)) == 0 ? 256 : uchar(ico.at(e));
        const int h = uchar(ico.at(e + 1)) == 0 ? 256 : uchar(ico.at(e + 1));
        const quint32 bytes = readU32(ico, e + 8);
        const quint32 offset = readU32(ico, e + 12);
        if (quint64(offset) + bytes > quint64(ico.size()) || bytes < 8)
            return fail(QStringLiteral("entry %1 points outside the file").arg(i));

        const QByteArray data = ico.mid(offset, bytes);
        static const QByteArray pngMagic("\x89PNG\r\n\x1a\n", 8);
        if (data.startsWith(pngMagic)) {
            QImage decoded;
            if (!decoded.loadFromData(data, "PNG"))
                return fail(QStringLiteral("entry %1: PNG stream does not decode").arg(i));
            if (decoded.width() != w || decoded.height() != h)
                return fail(QStringLiteral("entry %1: PNG is %2x%3, directory says %4x%5")
                                .arg(i).arg(decoded.width()).arg(decoded.height()).arg(w).arg(h));
            lines << QStringLiteral("%1x%2 PNG %3 bytes").arg(w).arg(h).arg(bytes);
        } else {
            if (bytes < quint32(kBitmapInfoHeaderSize) || readU32(data, 0) != quint32(kBitmapInfoHeaderSize))
                return fail(QStringLiteral("entry %1: not a PNG and no BITMAPINFOHEADER").arg(i));
            const qint32 bw = qint32(readU32(data, 4));
            const qint32 bh = qint32(readU32(data, 8));
            const int bpp = readU16(data, 14);
            if (bw != w || bh != h * 2 || bpp != 32)
                return fail(QStringLiteral("entry %1: DIB header %2x%3@%4 inconsistent with %5x%6")
                                .arg(i).arg(bw).arg(bh).arg(bpp).arg(w).arg(h));
            const quint32 expected = quint32(kBitmapInfoHeaderSize + w * 4 * h + ((w + 31) / 32) * 4 * h);
            if (bytes != expected)
                return fail(QStringLiteral("entry %1: DIB is %2 bytes, expected %3").arg(i).arg(bytes).arg(expected));
            lines << QStringLiteral("%1x%2 BMP %3 bytes").arg(w).arg(h).arg(bytes);
        }
    }
    if (summary)
        *summary = lines.join(QLatin1Char('\n'));
    return true;
}

} // namespace flipx::icongen
