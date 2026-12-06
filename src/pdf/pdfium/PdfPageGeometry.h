#pragma once

// PRIVATE to the PDF module. Must only be used with the PDFium lock held.

#include <fpdfview.h>

#include <QPointF>
#include <QRectF>
#include <QTransform>

namespace flipx::pdfium {

// The single mapping between PDF page space (points, origin bottom-left of
// the page's coordinate system, unrotated) and FlipX's normalized displayed
// space ([0,1]^2, origin top-left of the page as displayed after the page's
// intrinsic /Rotate *and* the extra view rotation).
//
// The affine transform is derived from PDFium itself: three page-space points
// are pushed through FPDF_PageToDevice for a large virtual square device of
// kVirtualDeviceSize pixels with the requested view rotation, which yields
// exactly the matrix PDFium uses for rendering (cropbox offset, /Rotate and
// view rotation included). Everything else is plain double arithmetic, so
// mapping hundreds of rects costs nothing extra.
class PageGeometry {
public:
    // Large virtual device so integer rounding inside FPDF_PageToDevice is
    // negligible (~1e-6 of the page).
    static constexpr int kVirtualDeviceSize = 1 << 20;

    PageGeometry() = default;
    PageGeometry(FPDF_PAGE page, int viewRotation);

    bool isValid() const { return m_valid; }

    QPointF toNormalized(QPointF pagePoint) const;
    QPointF toPage(QPointF normalizedPoint) const;

    // Bounding rect of the mapped page-space rectangle (any corner order),
    // clipped to [0,1]^2. Returns a null rect if it lies entirely outside.
    QRectF toNormalized(double left, double top, double right, double bottom) const;

    // Converts a normalized tolerance into page-space x/y tolerances.
    QPointF pageTolerance(qreal normalizedTolerance) const;

    // True if the page's x axis (the direction of ordinary text lines) runs
    // horizontally in displayed space, i.e. the combined rotation is 0 or 180.
    bool pageXAxisHorizontal() const;

    // Normalizes any integer to 0..3 quarter turns.
    static int normalizeRotation(int rotation) { return ((rotation % 4) + 4) % 4; }

private:
    QTransform m_toNorm;
    QTransform m_toPage;
    bool m_valid = false;
};

} // namespace flipx::pdfium
