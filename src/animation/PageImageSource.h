#pragma once

#include <QImage>
#include <QObject>
#include <QSize>
#include <QSizeF>

namespace flipx {

enum class ImageUrgency { Visible, Adjacent, Prefetch };

// Supplies page images to PageCurlItem. Implemented by the reader's
// PageManager on top of PdfRenderer + PageTextureCache; tests can provide
// solid-colour images.
class PageImageSource : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    virtual int pageCount() const = 0;
    // Displayed page size in points (after intrinsic + view rotation).
    virtual QSizeF pageSize(int page) const = 0;
    // Best image available *now* for `page` (possibly lower resolution than
    // requested, or null while nothing is rendered) and makes sure an image of
    // `desiredPixelSize` gets rendered. Must return quickly (GUI thread).
    virtual QImage image(int page, QSize desiredPixelSize, ImageUrgency urgency) = 0;

signals:
    // A better image for `page` is available; callers should re-query.
    void imageUpdated(int page);
    // Document, rotation or page geometry changed: drop everything.
    void sourceReset();
};

} // namespace flipx
