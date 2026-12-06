#pragma once

#include "AnimationController.h"
#include "GestureController.h"
#include "PageCurlEngine.h"
#include "PageImageSource.h"

#include <QColor>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRectF>
#include <QTimer>

namespace flipx {

// ===========================================================================
// PageCurlItem — renders the open book and the page-curl animation.
// ===========================================================================
// QML type `PageCurlItem` (module FlipX.Backend).
//
// The item draws the current spread (one or two pages, laid out to fit the
// item while preserving the page aspect ratio, with a soft spine shadow) and,
// while the AnimationController is busy, the turning page as a deformed mesh
// with custom RHI shaders (shaders/pagecurl.vert/.frag, shadow.vert/.frag):
// curved deformation, diffuse lighting from the cylinder normal, a specular
// highlight along the crest, ambient-occlusion darkening near the fold,
// shaded/translucent backside and soft cast shadows.
//
// Scene graph layout (back to front):
//   static pages (QSGImageNode — also works with the software backend)
//   fold shadow on the revealed page        (ShadowMaterial)
//   flap drop shadow                         (ShadowMaterial)
//   turning page mesh                        (PageCurlMaterial, two textures)
// Geometry is rebuilt on the GUI thread in updatePolish() and handed to the
// render thread in updatePaintNode(); textures are created on the render
// thread and reused by QImage::cacheKey(), so an image is uploaded once.
//
// Rendering of a turn at model progress m (see AnimationController) uses
// spreads A (before) and B (after) of the forward model:
//   forward : A = current, B = target          backward: A = target, B = current
//   Double page:  left static = A.first, right static (revealed) = B.second,
//                 turning page front = A.second, back = B.first.
//   Single page:  revealed = B.first, turning front = A.first, back = the
//                 same page mirrored and washed with paper colour; the flap
//                 fades out over the last 15 % of the turn (and in, reversed).
//
// When the scene graph runs on the software backend, curlSupported is false
// and the item only draws static pages; the reader then navigates instantly.
// ===========================================================================
class PageCurlItem : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(flipx::PageImageSource* source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(flipx::AnimationController* controller READ controller WRITE setController NOTIFY controllerChanged)
    Q_PROPERTY(bool doublePage READ doublePage WRITE setDoublePage NOTIFY doublePageChanged)
    Q_PROPERTY(QColor paperColor READ paperColor WRITE setPaperColor NOTIFY paperColorChanged)
    Q_PROPERTY(bool pageShadows READ pageShadows WRITE setPageShadows NOTIFY pageShadowsChanged)
    // "low" | "medium" | "high": mesh density and shadow quality.
    Q_PROPERTY(QString quality READ quality WRITE setQuality NOTIFY qualityChanged)
    Q_PROPERTY(bool dragToTurn READ dragToTurn WRITE setDragToTurn NOTIFY interactionChanged)
    Q_PROPERTY(bool cornerInteraction READ cornerInteraction WRITE setCornerInteraction NOTIFY interactionChanged)
    Q_PROPERTY(qreal cornerSize READ cornerSize WRITE setCornerSize NOTIFY interactionChanged)
    // When false the item ignores pointer input (e.g. while zoomed in and
    // panning, or while text selection mode is active).
    Q_PROPERTY(bool interactive READ interactive WRITE setInteractive NOTIFY interactionChanged)
    Q_PROPERTY(bool curlSupported READ curlSupported NOTIFY curlSupportedChanged)
    // Item-space rectangles of the *current* spread's pages (empty when the
    // slot is empty). Overlays (links, selection, search highlights) use them.
    Q_PROPERTY(QRectF firstPageRect READ firstPageRect NOTIFY pageRectsChanged)
    Q_PROPERTY(QRectF secondPageRect READ secondPageRect NOTIFY pageRectsChanged)
    Q_PROPERTY(QRectF bookRect READ bookRect NOTIFY pageRectsChanged)

public:
    explicit PageCurlItem(QQuickItem* parent = nullptr);
    ~PageCurlItem() override;

    PageImageSource* source() const { return m_source; }
    void setSource(PageImageSource* source);
    AnimationController* controller() const { return m_controller; }
    void setController(AnimationController* controller);
    bool doublePage() const { return m_doublePage; }
    void setDoublePage(bool on);
    QColor paperColor() const { return m_paperColor; }
    void setPaperColor(const QColor& c);
    bool pageShadows() const { return m_pageShadows; }
    void setPageShadows(bool on);
    QString quality() const { return m_quality; }
    void setQuality(const QString& q);
    bool dragToTurn() const { return m_gestureConfig.dragToTurn; }
    void setDragToTurn(bool on);
    bool cornerInteraction() const { return m_gestureConfig.cornerInteraction; }
    void setCornerInteraction(bool on);
    qreal cornerSize() const { return m_gestureConfig.cornerSize; }
    void setCornerSize(qreal s);
    bool interactive() const { return m_interactive; }
    void setInteractive(bool on);
    bool curlSupported() const { return m_curlSupported; }

    QRectF firstPageRect() const { return m_firstRect; }
    QRectF secondPageRect() const { return m_secondRect; }
    QRectF bookRect() const { return m_bookRect; }

    // Page index under an item-space point for the current spread, or -1.
    Q_INVOKABLE int pageAt(QPointF itemPos) const;
    // Normalized position inside that page (0..1), or (-1,-1).
    Q_INVOKABLE QPointF mapToPage(QPointF itemPos) const;

signals:
    void sourceChanged();
    void controllerChanged();
    void doublePageChanged();
    void paperColorChanged();
    void pageShadowsChanged();
    void qualityChanged();
    void interactionChanged();
    void curlSupportedChanged();
    void pageRectsChanged();
    // A click that did not turn a page (e.g. at the last page) — QML may show
    // feedback. `page` is the page under the pointer or -1.
    void blockedTurn(flipx::turn::Direction direction);

protected:
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
    void updatePolish() override;
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;
    void releaseResources() override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseUngrabEvent() override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;
    void touchEvent(QTouchEvent* event) override;
    void touchUngrabEvent() override;

private:
    struct RenderData; // geometry + images snapshot handed to the render thread
    struct TurnView;   // spreads/geometry of the turn (or hover peek) to draw

    void scheduleRebuild();
    void relayout();
    void refreshImages();
    QSize desiredPixelSize(const QRectF& rect) const;
    QPointF toModelNormalized(QPointF itemPos, TurnDirection direction) const;
    void updateCurlSupport();
    void onSourceImageUpdated(int page);
    void onSourceReset();
    void onControllerFrame();
    void connectWindow(QQuickWindow* window);

    // Pointer handling shared by mouse and touch.
    bool handlePress(QPointF pos, qint64 timeMs);
    void handleMove(QPointF pos, qint64 timeMs);
    void handleRelease(QPointF pos, qint64 timeMs);
    void handleCancel();
    void updateHover(QPointF pos);
    void setPeekTarget(qreal target);
    void onPeekTick();

    // Snapshot helpers (GUI thread, from updatePolish).
    QImage imageFor(int page) const;
    bool currentTurnView(TurnView* view) const;
    void buildTurn(const TurnView& view, RenderData& rd);

    QPointer<PageImageSource> m_source;
    QPointer<AnimationController> m_controller;
    bool m_doublePage = true;
    QColor m_paperColor = QColor(0xFB, 0xF8, 0xF1);
    bool m_pageShadows = true;
    QString m_quality = QStringLiteral("high");
    bool m_interactive = true;
    bool m_curlSupported = true;

    GestureController::Config m_gestureConfig;
    GestureController m_gesture;
    PageCurlEngine m_engine;

    QRectF m_firstRect;
    QRectF m_secondRect;
    QRectF m_bookRect;
    // Layout boxes, also for empty slots (left box is empty in single mode;
    // the single page uses m_rightBox).
    QRectF m_leftBox;
    QRectF m_rightBox;
    Spread m_layoutSpread;
    Spread m_imageTarget;
    QHash<int, QImage> m_images; // page -> best image currently available

    // Hover "peek": small curl previewing a grabbable corner.
    bool m_peeking = false;
    TurnDirection m_peekDirection = TurnDirection::Forward;
    GrabCorner m_peekCorner = GrabCorner::Bottom;
    qreal m_peekAmount = 0;
    qreal m_peekTarget = 0;
    QTimer m_peekTimer;
    QElapsedTimer m_peekClock;

    // Pointer state.
    QPointF m_pressPos;
    int m_touchId = -1;
    bool m_hoverCursor = false;

    QPointer<QQuickWindow> m_window;
    QList<QMetaObject::Connection> m_windowConnections;

    RenderData* m_pending = nullptr; // built in updatePolish, consumed in updatePaintNode (owned)
};

} // namespace flipx
