#pragma once

#include <QList>
#include <QObject>
#include <QSizeF>
#include <QString>

namespace flipx {

// Zoom state for the reader. In FitPage / FitWidth modes the effective scale
// follows the viewport; in Custom mode `factor` is relative to FitPage (1.0 =
// whole page/spread visible). Factors are clamped to [kMin, kMax].
class ZoomController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString mode READ modeString NOTIFY changed)   // "fitPage" | "fitWidth" | "custom"
    Q_PROPERTY(qreal factor READ factor NOTIFY changed)        // effective factor relative to fit-page
    Q_PROPERTY(int percent READ percent NOTIFY changed)        // relative to 100% actual size (1 pt shown as 96/72 logical px)
    Q_PROPERTY(bool zoomed READ isZoomed NOTIFY changed)       // content larger than viewport

public:
    enum class Mode { FitPage, FitWidth, Custom };

    static constexpr qreal kMin = 0.25;
    static constexpr qreal kMax = 6.0;

    explicit ZoomController(QObject* parent = nullptr);

    Mode mode() const { return m_mode; }
    QString modeString() const;
    void setModeString(const QString& mode);

    // Inputs: viewport size and the unscaled content size (pages in points).
    void setViewport(const QSizeF& viewport);
    void setContentSize(const QSizeF& contentPoints);

    qreal factor() const;          // relative to fit-page
    int percent() const;           // relative to actual size
    bool isZoomed() const;
    // Scale from content points to item pixels for the current state.
    qreal contentScale() const;

    Q_INVOKABLE void zoomIn();     // next step up   (steps: 25..600 % of fit-page)
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void fitPage();
    Q_INVOKABLE void fitWidth();
    Q_INVOKABLE void setFactor(qreal factor); // custom, relative to fit-page
    Q_INVOKABLE void reset() { fitPage(); }
    // Custom zoom showing the content at its physical size (percent() == 100).
    // Stays at 100 % across viewport/content changes until another zoom
    // command is issued.
    Q_INVOKABLE void actualSize();

    // 100 % zoom: 1 pt = 1/72 inch shown at 96 logical px per inch.
    static constexpr qreal kActualSizeScale = 96.0 / 72.0;
    // Custom zoom steps, relative to fit-page (ascending).
    static const QList<qreal>& steps();

signals:
    void changed();

private:
    qreal fitPageScale() const;
    qreal fitWidthScale() const;
    void setState(Mode mode, qreal customFactor, bool actualSize);

    bool m_actualSize = false; // Custom mode pinned to 100 %

    Mode m_mode = Mode::FitPage;
    qreal m_customFactor = 1.0;
    QSizeF m_viewport{800, 600};
    QSizeF m_content{612, 792};
};

} // namespace flipx
