#include "ZoomController.h"

#include <QtMath>

#include <algorithm>
#include <cmath>

namespace flipx {

namespace {
constexpr qreal kEpsilon = 1e-3;

bool validSize(const QSizeF& s)
{
    return std::isfinite(s.width()) && std::isfinite(s.height()) && s.width() > 0 && s.height() > 0;
}
} // namespace

const QList<qreal>& ZoomController::steps()
{
    static const QList<qreal> kSteps{0.25, 0.33, 0.5, 0.67, 0.75, 0.9, 1.0, 1.1, 1.25,
                                     1.5,  1.75, 2.0, 2.5,  3.0,  4.0, 5.0, 6.0};
    return kSteps;
}

ZoomController::ZoomController(QObject* parent) : QObject(parent) {}

QString ZoomController::modeString() const
{
    switch (m_mode) {
    case Mode::FitPage: return QStringLiteral("fitPage");
    case Mode::FitWidth: return QStringLiteral("fitWidth");
    case Mode::Custom: return QStringLiteral("custom");
    }
    return QStringLiteral("fitPage");
}

void ZoomController::setModeString(const QString& mode)
{
    const QString m = mode.trimmed();
    if (m.compare(QLatin1String("fitWidth"), Qt::CaseInsensitive) == 0)
        fitWidth();
    else if (m.compare(QLatin1String("custom"), Qt::CaseInsensitive) == 0)
        setFactor(m_customFactor);
    else if (m == QLatin1String("100") || m.compare(QLatin1String("actual"), Qt::CaseInsensitive) == 0
             || m.compare(QLatin1String("actualSize"), Qt::CaseInsensitive) == 0)
        actualSize();
    else
        fitPage();
}

void ZoomController::setViewport(const QSizeF& viewport)
{
    if (!validSize(viewport) || viewport == m_viewport)
        return;
    m_viewport = viewport;
    emit changed();
}

void ZoomController::setContentSize(const QSizeF& contentPoints)
{
    if (!validSize(contentPoints) || contentPoints == m_content)
        return;
    m_content = contentPoints;
    emit changed();
}

qreal ZoomController::fitPageScale() const
{
    if (!validSize(m_viewport) || !validSize(m_content))
        return 1.0;
    return std::min(m_viewport.width() / m_content.width(), m_viewport.height() / m_content.height());
}

qreal ZoomController::fitWidthScale() const
{
    if (!validSize(m_viewport) || !validSize(m_content))
        return 1.0;
    return m_viewport.width() / m_content.width();
}

qreal ZoomController::factor() const
{
    switch (m_mode) {
    case Mode::FitPage: return 1.0;
    case Mode::FitWidth: return fitWidthScale() / fitPageScale();
    case Mode::Custom:
        if (m_actualSize)
            return std::clamp(kActualSizeScale / fitPageScale(), kMin, kMax);
        return m_customFactor;
    }
    return 1.0;
}

qreal ZoomController::contentScale() const
{
    return fitPageScale() * factor();
}

int ZoomController::percent() const
{
    return int(std::lround(contentScale() / kActualSizeScale * 100.0));
}

bool ZoomController::isZoomed() const
{
    const qreal s = contentScale();
    return m_content.width() * s > m_viewport.width() + 0.5 || m_content.height() * s > m_viewport.height() + 0.5;
}

void ZoomController::setState(Mode mode, qreal customFactor, bool actual)
{
    const qreal oldFactor = factor();
    const Mode oldMode = m_mode;
    const bool oldActual = m_actualSize;
    const qreal oldCustom = m_customFactor;

    m_mode = mode;
    m_customFactor = std::clamp(customFactor, kMin, kMax);
    m_actualSize = actual;

    if (oldMode != m_mode || oldActual != m_actualSize || !qFuzzyCompare(oldCustom, m_customFactor)
        || !qFuzzyCompare(oldFactor, factor()))
        emit changed();
}

void ZoomController::zoomIn()
{
    const qreal current = factor();
    for (qreal step : steps()) {
        if (step > current + kEpsilon) {
            setFactor(step);
            return;
        }
    }
    setFactor(kMax);
}

void ZoomController::zoomOut()
{
    const qreal current = factor();
    const auto& s = steps();
    for (auto it = s.crbegin(); it != s.crend(); ++it) {
        if (*it < current - kEpsilon) {
            setFactor(*it);
            return;
        }
    }
    setFactor(kMin);
}

void ZoomController::fitPage()
{
    setState(Mode::FitPage, m_customFactor, false);
}

void ZoomController::fitWidth()
{
    setState(Mode::FitWidth, m_customFactor, false);
}

void ZoomController::setFactor(qreal factor)
{
    if (!std::isfinite(factor))
        return;
    setState(Mode::Custom, factor, false);
}

void ZoomController::actualSize()
{
    setState(Mode::Custom, std::clamp(kActualSizeScale / fitPageScale(), kMin, kMax), true);
}

} // namespace flipx
