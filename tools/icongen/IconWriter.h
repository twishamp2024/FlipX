#pragma once

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QString>

class QSvgRenderer;

namespace flipx::icongen {

// Renders the whole SVG document into a size x size ARGB32 image (straight,
// non-premultiplied alpha). Sizes below 64 px are rendered at 4x and
// downsampled with area averaging, which keeps thin features from
// disappearing or aliasing.
QImage renderSvg(QSvgRenderer& renderer, int size);

// PNG bytes of an image (empty on failure).
QByteArray encodePng(const QImage& image);

// One image inside an .ico container.
struct IcoImage {
    int size = 0;       // width == height, 1..256
    QByteArray data;    // PNG stream or a DIB (BITMAPINFOHEADER + XOR + AND)
    bool png = false;
};

// Encodes a 32-bit BGRA DIB as stored in .ico files: BITMAPINFOHEADER with
// doubled height, bottom-up XOR bitmap, then the 1-bpp AND mask (set where
// alpha is 0, for legacy renderers that ignore the alpha channel).
QByteArray encodeIcoDib(const QImage& image);

// Assembles ICONDIR + ICONDIRENTRY[] + image data. Entries must be 1..256 px.
QByteArray buildIco(const QList<IcoImage>& images);

// Parses an .ico container and checks every entry (offsets, sizes, PNG
// streams decode to the advertised size, DIB headers are consistent).
// On success fills `summary` with one line per entry.
bool verifyIco(const QByteArray& ico, QString* summary, QString* error);

} // namespace flipx::icongen
