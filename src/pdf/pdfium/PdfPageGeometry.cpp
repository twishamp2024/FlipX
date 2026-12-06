#include "pdf/pdfium/PdfPageGeometry.h"

#include "core/Logger.h"

#include <QtMath>

#include <algorithm>
#include <cmath>

namespace flipx::pdfium {

PageGeometry::PageGeometry(FPDF_PAGE page, int viewRotation)
{
    if (!page)
        return;
    const int rotate = normalizeRotation(viewRotation);
    const int n = kVirtualDeviceSize;

    // Probe with three corners of the page's own box (the box PDFium maps
    // onto the device). Their device coordinates lie inside [0, n] whatever
    // the box offset or size, so the int outputs can never overflow, and the
    // probe vectors are as long as possible for precision.
    FS_RECTF box{};
    if (!FPDF_GetPageBoundingBox(page, &box) || !std::isfinite(box.left) || !std::isfinite(box.right)
        || !std::isfinite(box.top) || !std::isfinite(box.bottom)) {
        qCWarning(lcPdf) << "Page has no usable bounding box; page geometry unavailable";
        return;
    }
    const double x0 = box.left, y0 = box.bottom;
    const double dx = double(box.right) - x0;
    const double dy = double(box.top) - y0;
    if (std::abs(dx) < 1e-6 || std::abs(dy) < 1e-6) {
        qCWarning(lcPdf) << "Degenerate page box; page geometry unavailable";
        return;
    }

    int ox = 0, oy = 0, xx = 0, xy = 0, yx = 0, yy = 0;
    if (!FPDF_PageToDevice(page, 0, 0, n, n, rotate, x0, y0, &ox, &oy)
        || !FPDF_PageToDevice(page, 0, 0, n, n, rotate, x0 + dx, y0, &xx, &xy)
        || !FPDF_PageToDevice(page, 0, 0, n, n, rotate, x0, y0 + dy, &yx, &yy)) {
        qCWarning(lcPdf) << "FPDF_PageToDevice failed; page geometry unavailable";
        return;
    }

    // norm = M * page:  nx = m11*px + m21*py + tx ; ny = m12*px + m22*py + ty
    const double scale = 1.0 / double(n);
    const double m11 = double(xx - ox) / dx * scale;
    const double m12 = double(xy - oy) / dx * scale;
    const double m21 = double(yx - ox) / dy * scale;
    const double m22 = double(yy - oy) / dy * scale;
    const double tx = double(ox) * scale - (m11 * x0 + m21 * y0);
    const double ty = double(oy) * scale - (m12 * x0 + m22 * y0);
    m_toNorm = QTransform(m11, m12, m21, m22, tx, ty);

    bool invertible = false;
    m_toPage = m_toNorm.inverted(&invertible);
    const double det = m11 * m22 - m12 * m21;
    m_valid = invertible && std::isfinite(det) && std::abs(det) > 1e-12;
    if (!m_valid)
        qCWarning(lcPdf) << "Degenerate page geometry (zero-sized page box?)";
}

QPointF PageGeometry::toNormalized(QPointF pagePoint) const
{
    return m_toNorm.map(pagePoint);
}

QPointF PageGeometry::toPage(QPointF normalizedPoint) const
{
    return m_toPage.map(normalizedPoint);
}

QRectF PageGeometry::toNormalized(double left, double top, double right, double bottom) const
{
    if (!m_valid)
        return {};
    const QPointF a = m_toNorm.map(QPointF(left, top));
    const QPointF b = m_toNorm.map(QPointF(right, bottom));
    const QPointF c = m_toNorm.map(QPointF(left, bottom));
    const QPointF d = m_toNorm.map(QPointF(right, top));
    const double x0 = std::min({a.x(), b.x(), c.x(), d.x()});
    const double x1 = std::max({a.x(), b.x(), c.x(), d.x()});
    const double y0 = std::min({a.y(), b.y(), c.y(), d.y()});
    const double y1 = std::max({a.y(), b.y(), c.y(), d.y()});
    if (!std::isfinite(x0) || !std::isfinite(x1) || !std::isfinite(y0) || !std::isfinite(y1))
        return {};
    const double cx0 = std::clamp(x0, 0.0, 1.0);
    const double cx1 = std::clamp(x1, 0.0, 1.0);
    const double cy0 = std::clamp(y0, 0.0, 1.0);
    const double cy1 = std::clamp(y1, 0.0, 1.0);
    if (cx1 < cx0 || cy1 < cy0 || (x1 < 0.0 || x0 > 1.0 || y1 < 0.0 || y0 > 1.0))
        return {};
    return QRectF(QPointF(cx0, cy0), QPointF(cx1, cy1));
}

QPointF PageGeometry::pageTolerance(qreal normalizedTolerance) const
{
    if (!m_valid)
        return {};
    const qreal t = std::max<qreal>(0.0, normalizedTolerance);
    // Map the normalized tolerance box's axis vectors into page space and take
    // the extent along each page axis.
    const double tx = (std::abs(m_toPage.m11()) + std::abs(m_toPage.m21())) * t;
    const double ty = (std::abs(m_toPage.m12()) + std::abs(m_toPage.m22())) * t;
    return {tx, ty};
}

bool PageGeometry::pageXAxisHorizontal() const
{
    return std::abs(m_toNorm.m11()) >= std::abs(m_toNorm.m12());
}

} // namespace flipx::pdfium
