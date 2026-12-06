#include "animation/PageCurlItem.h"

#include "animation/PageCurlMaterials.h"
#include "core/Logger.h"

#include <QCursor>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QSGGeometryNode>
#include <QSGImageNode>
#include <QSGNode>
#include <QSGOpacityNode>
#include <QSGRendererInterface>
#include <QSGTexture>
#include <QTouchEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace flipx {

namespace {

constexpr qreal kPeekAmount = 0.06;          // model progress of the hover peek
constexpr qreal kPeekTimeConstantMs = 70.0;  // peek easing
constexpr qreal kSingleFlapFade = 0.15;      // single page: flap fades over the last 15 %
constexpr qreal kSingleBackWash = 0.82;      // single page: back is mostly paper
constexpr qreal kSpineShadow = 0.16;         // gutter darkening at the spine
constexpr qreal kSpineWidth = 0.08;          // gutter width, fraction of the page width
constexpr int kMaxPreload = 4;               // neighbour pages uploaded ahead of a turn
constexpr QSizeF kDefaultPageSize(612, 792); // US Letter in points, used if the source has no size

int meshColumns(const QString& quality)
{
    if (quality == QLatin1String("low"))
        return 16;
    if (quality == QLatin1String("medium"))
        return 28;
    return 44;
}

// Snaps down to the device-pixel grid (with a small tolerance against FP
// noise), so a laid-out box never exceeds the space it was fitted into.
inline qreal snap(qreal v, qreal dpr) { return std::floor(v * dpr + 1e-6) / dpr; }

QImage makeSpineGradient()
{
    // Alpha profile identical to the shader's gutter term:
    // darkness(t) = kSpineShadow * t^2.2, t = 0 at the outer end, 1 at the spine.
    QImage img(256, 1, QImage::Format_ARGB32_Premultiplied);
    for (int x = 0; x < img.width(); ++x) {
        const qreal t = qreal(x) / (img.width() - 1);
        const int a = qBound(0, int(std::lround(255.0 * kSpineShadow * std::pow(t, 2.2))), 255);
        img.setPixel(x, 0, qRgba(0, 0, 0, a));
    }
    return img;
}

// A node whose subtree can be switched off without detaching it (which would
// force the renderer to rebuild its batches).
class SwitchNode : public QSGNode {
public:
    void setVisible(bool visible)
    {
        if (m_blocked == !visible)
            return;
        m_blocked = !visible;
        markDirty(DirtySubtreeBlocked);
    }
    bool isSubtreeBlocked() const override { return m_blocked; }

private:
    bool m_blocked = false;
};

// Root paint node. Owns every GPU texture the item uses, so all of them die
// with the node tree on the render thread — whether the item is destroyed,
// moved to another window or the scene graph is invalidated.
class BookNode : public QSGNode {
public:
    ~BookNode() override
    {
        for (const TextureEntry& e : std::as_const(textures))
            delete e.texture;
        delete fallback;
        delete gradient;
        for (QSGTexture* t : retired)
            delete t;
    }

    struct TextureEntry {
        QSGTexture* texture = nullptr;
        quint64 frame = 0;
    };

    QHash<qint64, TextureEntry> textures; // QImage::cacheKey -> texture
    QSGTexture* fallback = nullptr;       // 1x1 paper colour
    QRgb fallbackColor = 0;
    QSGTexture* gradient = nullptr;       // spine shading
    std::vector<QSGTexture*> retired;     // deleted after the nodes stopped using them
    quint64 frame = 0;

    QSGOpacityNode* preloadGroup = nullptr;
    std::array<QSGImageNode*, kMaxPreload> preload{};
    std::array<QSGImageNode*, 2> pages{};
    std::array<QSGImageNode*, 2> spines{};
    SwitchNode* turnGroup = nullptr;
    QSGGeometryNode* foldShadow = nullptr;
    QSGGeometryNode* curlFront = nullptr;
    QSGGeometryNode* flapShadow = nullptr;
    QSGGeometryNode* curlLifted = nullptr;
};

QSGGeometryNode* makeShadowNode()
{
    auto* node = new QSGGeometryNode;
    auto* geometry = new QSGGeometry(ShadowMaterial::attributes(), 0, 0, QSGGeometry::UnsignedShortType);
    geometry->setDrawingMode(QSGGeometry::DrawTriangles);
    geometry->setVertexDataPattern(QSGGeometry::DynamicPattern);
    geometry->setIndexDataPattern(QSGGeometry::DynamicPattern);
    node->setGeometry(geometry);
    node->setFlag(QSGNode::OwnsGeometry);
    auto* material = new ShadowMaterial;
    material->setColor(QColor(24, 16, 8, 255));
    node->setMaterial(material);
    node->setFlag(QSGNode::OwnsMaterial);
    return node;
}

QSGGeometryNode* makeCurlNode()
{
    auto* node = new QSGGeometryNode;
    auto* geometry = new QSGGeometry(PageCurlMaterial::attributes(), 0, 0, QSGGeometry::UnsignedShortType);
    geometry->setDrawingMode(QSGGeometry::DrawTriangles);
    geometry->setVertexDataPattern(QSGGeometry::DynamicPattern);
    geometry->setIndexDataPattern(QSGGeometry::DynamicPattern);
    node->setGeometry(geometry);
    node->setFlag(QSGNode::OwnsGeometry);
    node->setMaterial(new PageCurlMaterial);
    node->setFlag(QSGNode::OwnsMaterial);
    return node;
}

// Copies a shadow mesh into a node. The geometry only grows (rounded up), the
// unused tail is padded with degenerate triangles, so steady-state frames do
// not reallocate.
void fillShadow(QSGGeometryNode* node, const std::vector<ShadowVertex>& vertices,
                const std::vector<std::uint16_t>& indices)
{
    QSGGeometry* g = node->geometry();
    const int needV = std::max(1, int(vertices.size()));
    const int needI = std::max(3, int(indices.size()));
    if (g->vertexCount() < needV || g->indexCount() < needI) {
        const int capV = std::max(g->vertexCount(), (needV + 127) / 128 * 128);
        const int capI = std::max(g->indexCount(), (needI + 383) / 384 * 384);
        g->allocate(capV, capI);
    }
    auto* v = static_cast<ShadowVertex*>(g->vertexData());
    if (!vertices.empty())
        std::memcpy(v, vertices.data(), vertices.size() * sizeof(ShadowVertex));
    else
        v[0] = ShadowVertex{0, 0, 0};
    for (int i = int(vertices.size()); i < g->vertexCount(); ++i)
        v[i] = ShadowVertex{v[0].x, v[0].y, 0};
    quint16* idx = g->indexDataAsUShort();
    if (!indices.empty())
        std::memcpy(idx, indices.data(), indices.size() * sizeof(std::uint16_t));
    std::fill(idx + indices.size(), idx + g->indexCount(), quint16(0));
    node->markDirty(QSGNode::DirtyGeometry);
}

// Copies the curl mesh into a node, keeping only the triangles [first, last)
// (the rest become degenerate). Both curl nodes share the vertex data layout
// and keep a fixed size, so they are never reallocated during a turn.
void fillCurl(QSGGeometryNode* node, const std::vector<CurlVertex>& vertices,
              const std::vector<std::uint16_t>& indices, std::size_t first, std::size_t last)
{
    QSGGeometry* g = node->geometry();
    const int nv = std::max(1, int(vertices.size()));
    const int ni = std::max(3, int(indices.size()));
    if (g->vertexCount() != nv || g->indexCount() != ni)
        g->allocate(nv, ni);
    auto* v = static_cast<CurlVertex*>(g->vertexData());
    if (!vertices.empty())
        std::memcpy(v, vertices.data(), vertices.size() * sizeof(CurlVertex));
    else
        v[0] = CurlVertex{0, 0, 0, 0, 0, 0, 1, -1};
    quint16* idx = g->indexDataAsUShort();
    first = std::min(first, indices.size());
    last = std::clamp(last, first, indices.size());
    const std::size_t count = last - first;
    if (count > 0)
        std::memcpy(idx, indices.data() + first, count * sizeof(std::uint16_t));
    std::fill(idx + count, idx + g->indexCount(), quint16(0));
    node->markDirty(QSGNode::DirtyGeometry);
}

} // namespace

// ===========================================================================
// Snapshot structures
// ===========================================================================

struct PageCurlItem::TurnView {
    Spread a;              // spread before the turn (forward model)
    Spread b;              // spread after the turn
    qreal modelProgress = 0;
    QPointF dragPx;        // grabbed point in model pixels
    GrabCorner corner = GrabCorner::Bottom;
    qreal edgeYPx = 0;
};

struct PageCurlItem::RenderData {
    struct Page {
        QRectF rect;
        QImage image;
        bool visible = false;
    };
    struct Spine {
        QRectF rect;
        bool mirrored = false;
        bool visible = false;
    };

    bool gpu = true;
    QColor paper;
    std::array<Page, 2> pages;
    std::array<Spine, 2> spines;
    std::vector<QImage> preload;
    QRectF preloadRect;

    bool turnActive = false;
    std::vector<CurlVertex> mesh;
    std::vector<std::uint16_t> indices;
    std::size_t flatIndexCount = 0;
    QImage front;
    QImage back;
    PageCurlMaterial::Params params;
    std::vector<ShadowVertex> foldVertices;
    std::vector<std::uint16_t> foldIndices;
    std::vector<ShadowVertex> flapVertices;
    std::vector<std::uint16_t> flapIndices;
};

// ===========================================================================
// Construction / properties
// ===========================================================================

PageCurlItem::PageCurlItem(QQuickItem* parent)
    : QQuickItem(parent)
    , m_pending(new RenderData)
{
    setFlag(ItemHasContents, true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setAcceptTouchEvents(true);
    m_gesture.setConfig(m_gestureConfig);

    m_peekTimer.setTimerType(Qt::PreciseTimer);
    m_peekTimer.setInterval(16);
    connect(&m_peekTimer, &QTimer::timeout, this, &PageCurlItem::onPeekTick);
}

PageCurlItem::~PageCurlItem()
{
    // GPU resources live in the node tree, which the scene graph destroys on
    // the render thread; only the CPU-side snapshot is ours.
    delete m_pending;
    m_pending = nullptr;
}

void PageCurlItem::setSource(PageImageSource* source)
{
    if (m_source == source)
        return;
    if (m_source)
        disconnect(m_source, nullptr, this, nullptr);
    m_source = source;
    if (m_source) {
        connect(m_source, &PageImageSource::imageUpdated, this, &PageCurlItem::onSourceImageUpdated);
        connect(m_source, &PageImageSource::sourceReset, this, &PageCurlItem::onSourceReset);
        connect(m_source, &QObject::destroyed, this, &PageCurlItem::onSourceReset);
    }
    m_images.clear();
    relayout();
    refreshImages();
    scheduleRebuild();
    emit sourceChanged();
}

void PageCurlItem::setController(AnimationController* controller)
{
    if (m_controller == controller)
        return;
    if (m_controller)
        disconnect(m_controller, nullptr, this, nullptr);
    m_controller = controller;
    if (m_controller) {
        connect(m_controller, &AnimationController::frameRequested, this, &PageCurlItem::onControllerFrame);
        connect(m_controller, &AnimationController::stateChanged, this, &PageCurlItem::onControllerFrame);
        connect(m_controller, &QObject::destroyed, this, [this] {
            m_layoutSpread = Spread{};
            relayout();
            refreshImages();
            scheduleRebuild();
        });
    }
    relayout();
    refreshImages();
    scheduleRebuild();
    emit controllerChanged();
}

void PageCurlItem::setDoublePage(bool on)
{
    if (m_doublePage == on)
        return;
    m_doublePage = on;
    setPeekTarget(0);
    relayout();
    refreshImages();
    scheduleRebuild();
    emit doublePageChanged();
}

void PageCurlItem::setPaperColor(const QColor& c)
{
    if (m_paperColor == c || !c.isValid())
        return;
    m_paperColor = c;
    scheduleRebuild();
    emit paperColorChanged();
}

void PageCurlItem::setPageShadows(bool on)
{
    if (m_pageShadows == on)
        return;
    m_pageShadows = on;
    scheduleRebuild();
    emit pageShadowsChanged();
}

void PageCurlItem::setQuality(const QString& q)
{
    const QString normalized = q.trimmed().toLower();
    if (normalized != QLatin1String("low") && normalized != QLatin1String("medium")
        && normalized != QLatin1String("high")) {
        qCWarning(lcAnim) << "PageCurlItem: unknown quality" << q << "(expected low, medium or high)";
        return;
    }
    if (m_quality == normalized)
        return;
    m_quality = normalized;
    scheduleRebuild();
    emit qualityChanged();
}

void PageCurlItem::setDragToTurn(bool on)
{
    if (m_gestureConfig.dragToTurn == on)
        return;
    m_gestureConfig.dragToTurn = on;
    m_gesture.setConfig(m_gestureConfig);
    emit interactionChanged();
}

void PageCurlItem::setCornerInteraction(bool on)
{
    if (m_gestureConfig.cornerInteraction == on)
        return;
    m_gestureConfig.cornerInteraction = on;
    m_gesture.setConfig(m_gestureConfig);
    if (!on)
        setPeekTarget(0);
    emit interactionChanged();
}

void PageCurlItem::setCornerSize(qreal s)
{
    if (!std::isfinite(s))
        return;
    s = std::clamp<qreal>(s, 0.02, 0.5);
    if (qFuzzyCompare(m_gestureConfig.cornerSize, s))
        return;
    m_gestureConfig.cornerSize = s;
    m_gesture.setConfig(m_gestureConfig);
    emit interactionChanged();
}

void PageCurlItem::setInteractive(bool on)
{
    if (m_interactive == on)
        return;
    m_interactive = on;
    if (!on) {
        handleCancel();
        setPeekTarget(0);
    }
    emit interactionChanged();
}

// ===========================================================================
// Layout and images
// ===========================================================================

void PageCurlItem::scheduleRebuild()
{
    polish();
    update();
}

void PageCurlItem::relayout()
{
    const Spread spread = m_controller ? m_controller->currentSpread() : Spread{};
    m_layoutSpread = spread;

    QRectF left;
    QRectF right;
    const QRectF avail = boundingRect();
    if (m_source && !spread.isEmpty() && avail.width() > 1 && avail.height() > 1) {
        const int pages = m_source->pageCount();
        int ref = spread.first >= 0 ? spread.first : spread.second;
        if (!m_doublePage)
            ref = spread.first >= 0 ? spread.first : spread.lowest();
        QSizeF ps = (ref >= 0 && ref < pages) ? m_source->pageSize(ref) : QSizeF();
        if (!(ps.width() > 0 && ps.height() > 0 && std::isfinite(ps.width()) && std::isfinite(ps.height())))
            ps = kDefaultPageSize;

        const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
        const int across = m_doublePage ? 2 : 1;
        const qreal scale = std::min(avail.width() / (across * ps.width()), avail.height() / ps.height());
        const qreal w = snap(ps.width() * scale, dpr);
        const qreal h = snap(ps.height() * scale, dpr);
        const qreal x0 = snap(avail.center().x() - across * w / 2, dpr);
        const qreal y0 = snap(avail.center().y() - h / 2, dpr);
        if (m_doublePage) {
            left = QRectF(x0, y0, w, h);
            right = QRectF(x0 + w, y0, w, h);
        } else {
            right = QRectF(x0, y0, w, h);
        }
    }
    m_leftBox = left;
    m_rightBox = right;
    m_gesture.setLayout(m_leftBox, m_rightBox, m_doublePage);

    QRectF first;
    QRectF second;
    QRectF book;
    if (!m_rightBox.isEmpty()) {
        if (m_doublePage) {
            if (spread.first >= 0)
                first = m_leftBox;
            if (spread.second >= 0)
                second = m_rightBox;
            book = m_leftBox.united(m_rightBox);
        } else {
            if (spread.first >= 0)
                first = m_rightBox;
            book = m_rightBox;
        }
    }
    if (first != m_firstRect || second != m_secondRect || book != m_bookRect) {
        m_firstRect = first;
        m_secondRect = second;
        m_bookRect = book;
        emit pageRectsChanged();
    }
}

QSize PageCurlItem::desiredPixelSize(const QRectF& rect) const
{
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    return QSize(std::max(1, int(std::lround(rect.width() * dpr))), std::max(1, int(std::lround(rect.height() * dpr))));
}

void PageCurlItem::refreshImages()
{
    if (!m_source || !m_controller || m_rightBox.isEmpty()) {
        m_images.clear();
        m_imageTarget = Spread{};
        return;
    }
    const int pageCount = m_source->pageCount();
    const QSize px = desiredPixelSize(m_rightBox);
    QHash<int, QImage> images;
    images.reserve(10);
    auto want = [&](const Spread& s, ImageUrgency urgency) {
        for (const int page : {s.first, s.second}) {
            if (page < 0 || page >= pageCount || images.contains(page))
                continue;
            images.insert(page, m_source->image(page, px, urgency));
        }
    };
    want(m_controller->currentSpread(), ImageUrgency::Visible);
    m_imageTarget = m_controller->isBusy() ? m_controller->targetSpread() : Spread{};
    if (m_controller->isBusy())
        want(m_imageTarget, ImageUrgency::Visible);
    // Neighbours: textures are ready before a turn starts.
    if (const auto next = m_controller->neighbor(TurnDirection::Forward))
        want(*next, ImageUrgency::Adjacent);
    if (const auto prev = m_controller->neighbor(TurnDirection::Backward))
        want(*prev, ImageUrgency::Adjacent);
    m_images = std::move(images);
}

QImage PageCurlItem::imageFor(int page) const
{
    return page >= 0 ? m_images.value(page) : QImage();
}

void PageCurlItem::onSourceImageUpdated(int page)
{
    if (!m_source || !m_controller || !m_images.contains(page) || m_rightBox.isEmpty())
        return;
    const Spread cur = m_controller->currentSpread();
    const bool visible = cur.contains(page) || m_imageTarget.contains(page);
    m_images.insert(page, m_source->image(page, desiredPixelSize(m_rightBox),
                                          visible ? ImageUrgency::Visible : ImageUrgency::Adjacent));
    scheduleRebuild();
}

void PageCurlItem::onSourceReset()
{
    m_images.clear();
    setPeekTarget(0);
    relayout();
    refreshImages();
    scheduleRebuild();
}

void PageCurlItem::onControllerFrame()
{
    if (!m_controller)
        return;
    if (m_controller->currentSpread() != m_layoutSpread) {
        relayout();
        refreshImages();
    } else if ((m_controller->isBusy() ? m_controller->targetSpread() : Spread{}) != m_imageTarget) {
        refreshImages();
    }
    if (m_controller->isBusy() && (m_peeking || m_peekAmount > 0)) {
        // A real turn takes over from the hover preview.
        m_peekTimer.stop();
        m_peeking = false;
        m_peekAmount = 0;
        m_peekTarget = 0;
    }
    scheduleRebuild();
}

void PageCurlItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size()) {
        relayout();
        refreshImages();
        scheduleRebuild();
    }
}

void PageCurlItem::itemChange(ItemChange change, const ItemChangeData& value)
{
    QQuickItem::itemChange(change, value);
    switch (change) {
    case ItemSceneChange:
        connectWindow(value.window);
        updateCurlSupport();
        relayout();
        refreshImages();
        scheduleRebuild();
        break;
    case ItemDevicePixelRatioHasChanged:
        relayout();
        refreshImages();
        scheduleRebuild();
        break;
    case ItemVisibleHasChanged:
        if (!value.boolValue) {
            handleCancel();
            setPeekTarget(0);
        }
        break;
    default:
        break;
    }
}

void PageCurlItem::connectWindow(QQuickWindow* win)
{
    for (const QMetaObject::Connection& c : std::as_const(m_windowConnections))
        disconnect(c);
    m_windowConnections.clear();
    m_window = win;
    if (!win)
        return;
    // Emitted on the render thread: queue to the GUI thread.
    m_windowConnections.append(connect(win, &QQuickWindow::sceneGraphInitialized, this,
                                       &PageCurlItem::updateCurlSupport, Qt::QueuedConnection));
    m_windowConnections.append(connect(win, &QQuickWindow::sceneGraphInvalidated, this,
                                       &PageCurlItem::updateCurlSupport, Qt::QueuedConnection));
}

void PageCurlItem::updateCurlSupport()
{
    QSGRendererInterface::GraphicsApi api = QQuickWindow::graphicsApi();
    if (QQuickWindow* win = window()) {
        if (QSGRendererInterface* ri = win->rendererInterface())
            api = ri->graphicsApi();
    }
    // Custom RHI materials need a real graphics API; the software and OpenVG
    // adaptations can only draw the static pages.
    const bool supported = api != QSGRendererInterface::Software && api != QSGRendererInterface::OpenVG;
    if (supported == m_curlSupported)
        return;
    m_curlSupported = supported;
    qCInfo(lcAnim) << "page curl" << (supported ? "enabled" : "disabled (software renderer)");
    if (!supported)
        setPeekTarget(0);
    scheduleRebuild();
    emit curlSupportedChanged();
}

void PageCurlItem::releaseResources()
{
    // Every GPU resource is owned by the paint node tree, which the window
    // deletes on its render thread; nothing to schedule here. Drop the
    // GUI-side references to large images that are no longer displayed.
    m_pending->preload.clear();
    m_pending->front = QImage();
    m_pending->back = QImage();
    QQuickItem::releaseResources();
}

int PageCurlItem::pageAt(QPointF itemPos) const
{
    const Spread spread = m_layoutSpread;
    if (!m_firstRect.isEmpty() && m_firstRect.contains(itemPos))
        return spread.first;
    if (!m_secondRect.isEmpty() && m_secondRect.contains(itemPos))
        return spread.second;
    return -1;
}

QPointF PageCurlItem::mapToPage(QPointF itemPos) const
{
    for (const QRectF& r : {m_firstRect, m_secondRect}) {
        if (!r.isEmpty() && r.contains(itemPos))
            return QPointF((itemPos.x() - r.left()) / r.width(), (itemPos.y() - r.top()) / r.height());
    }
    return QPointF(-1, -1);
}

QPointF PageCurlItem::toModelNormalized(QPointF itemPos, TurnDirection direction) const
{
    const QRectF box = m_rightBox;
    if (box.isEmpty())
        return QPointF(1, 1);
    const qreal y = (itemPos.y() - box.top()) / box.height();
    // Double page: the spine (model x = 0) is the left edge of the right page
    // and the left page covers model x in [-1, 0]. Single page: the spine is
    // the page's left edge; backward drags grab the left half and map to
    // [-1, -0.5] (the previous page lies turned to the left of the page).
    qreal x = (itemPos.x() - box.left()) / box.width();
    if (!m_doublePage && direction == TurnDirection::Backward)
        x -= 1.0;
    return QPointF(x, y);
}

// ===========================================================================
// Frame snapshot (GUI thread)
// ===========================================================================

bool PageCurlItem::currentTurnView(TurnView* view) const
{
    if (!m_controller || m_rightBox.isEmpty())
        return false;
    const qreal w = m_rightBox.width();
    const qreal h = m_rightBox.height();
    if (m_controller->isBusy()) {
        const bool forward = m_controller->direction() == TurnDirection::Forward;
        view->a = forward ? m_controller->currentSpread() : m_controller->targetSpread();
        view->b = forward ? m_controller->targetSpread() : m_controller->currentSpread();
        view->modelProgress = m_controller->modelProgress();
        const QPointF c = m_controller->curlPoint();
        view->dragPx = QPointF(c.x() * w, c.y() * h);
        view->corner = m_controller->corner();
        view->edgeYPx = c.y() * h;
        return true;
    }
    if (m_peekAmount > 1e-4 && m_curlSupported) {
        const auto other = m_controller->neighbor(m_peekDirection);
        if (!other)
            return false;
        const bool forward = m_peekDirection == TurnDirection::Forward;
        view->a = forward ? m_controller->currentSpread() : *other;
        view->b = forward ? *other : m_controller->currentSpread();
        view->modelProgress = forward ? m_peekAmount : 1.0 - m_peekAmount;
        view->corner = m_peekCorner;
        PageCurlEngine engine;
        engine.setPageSize(QSizeF(w, h));
        view->edgeYPx = m_peekCorner == GrabCorner::Top ? 0 : h;
        view->dragPx = engine.pathPoint(view->modelProgress, m_peekCorner, view->edgeYPx);
        return true;
    }
    return false;
}

void PageCurlItem::buildTurn(const TurnView& view, RenderData& rd)
{
    const QRectF box = m_rightBox;
    const qreal w = box.width();
    const qreal h = box.height();

    // Static pages under the turning one (see the header for the A/B rules).
    if (m_doublePage) {
        rd.pages[0] = {m_leftBox, imageFor(view.a.first), view.a.first >= 0};
        rd.pages[1] = {m_rightBox, imageFor(view.b.second), view.b.second >= 0};
        rd.spines[0].visible = view.a.first >= 0;
        rd.spines[1].visible = view.b.second >= 0;
    } else {
        rd.pages[0] = {m_rightBox, imageFor(view.b.first), view.b.first >= 0};
        rd.pages[1].visible = false;
    }

    const int frontPage = m_doublePage ? view.a.second : view.a.first;
    const int backPage = m_doublePage ? view.b.first : view.a.first;
    rd.front = imageFor(frontPage);
    rd.back = imageFor(backPage);

    PageCurlMaterial::Params& p = rd.params;
    p.paperColor = m_paperColor;
    p.backWash = m_doublePage ? 0.0f : float(kSingleBackWash);
    p.shadowStrength = m_pageShadows ? 1.0f : 0.0f;
    p.highlightStrength = 0.35f;
    p.spineShadow = m_doublePage ? float(kSpineShadow) : 0.0f;
    p.spineWidth = float(kSpineWidth);
    p.frontValid = !rd.front.isNull();
    p.backValid = !rd.back.isNull();
    qreal flap = 1.0;
    if (!m_doublePage) {
        const qreal t = std::clamp((1.0 - view.modelProgress) / kSingleFlapFade, 0.0, 1.0);
        flap = t * t * (3 - 2 * t);
    }
    p.flapOpacity = float(flap);

    // Geometry.
    m_engine.setPageSize(QSizeF(w, h));
    const CurlState state = m_engine.solve(view.dragPx, view.corner, view.edgeYPx);
    const int cols = meshColumns(m_quality);
    const int rows = std::clamp(int(std::lround(cols * h / std::max<qreal>(w, 1e-3))), 4, cols * 3);
    const QPointF origin = box.topLeft(); // model (0,0): spine top
    m_engine.buildMesh(state, cols, rows, origin, rd.mesh, rd.indices);
    rd.flatIndexCount = PageCurlEngine::flatFrontIndexCount(rd.mesh, rd.indices);

    rd.foldVertices.clear();
    rd.foldIndices.clear();
    rd.flapVertices.clear();
    rd.flapIndices.clear();
    if (m_pageShadows) {
        const QRectF reveal = m_rightBox;
        const QRectF book = m_doublePage ? m_leftBox.united(m_rightBox) : m_rightBox;
        m_engine.appendFoldShadow(state, origin, reveal, 1.0, rd.foldVertices, rd.foldIndices);
        m_engine.appendFlapShadow(state, origin, book, flap, rd.flapVertices, rd.flapIndices);
    }
    rd.turnActive = true;
}

void PageCurlItem::updatePolish()
{
    RenderData& rd = *m_pending;
    rd.gpu = m_curlSupported;
    rd.paper = m_paperColor;
    rd.turnActive = false;
    rd.preload.clear();
    rd.front = QImage();
    rd.back = QImage();
    for (auto& page : rd.pages)
        page = RenderData::Page{};
    for (auto& spine : rd.spines)
        spine = RenderData::Spine{};
    if (m_rightBox.isEmpty())
        return;

    // Spine shading geometry (double page): a gutter strip on each side.
    if (m_doublePage) {
        const qreal sw = m_rightBox.width() * kSpineWidth;
        rd.spines[0].rect = QRectF(m_rightBox.left() - sw, m_rightBox.top(), sw, m_rightBox.height());
        rd.spines[0].mirrored = false;
        rd.spines[1].rect = QRectF(m_rightBox.left(), m_rightBox.top(), sw, m_rightBox.height());
        rd.spines[1].mirrored = true;
    }

    TurnView view;
    if (m_curlSupported && currentTurnView(&view)) {
        buildTurn(view, rd);
        return;
    }

    // Idle (or no curl support): the current spread.
    const Spread cur = m_layoutSpread;
    if (m_doublePage) {
        rd.pages[0] = {m_leftBox, imageFor(cur.first), cur.first >= 0};
        rd.pages[1] = {m_rightBox, imageFor(cur.second), cur.second >= 0};
        rd.spines[0].visible = cur.first >= 0;
        rd.spines[1].visible = cur.second >= 0;
    } else {
        rd.pages[0] = {m_rightBox, imageFor(cur.first), cur.first >= 0};
    }

    // Pre-upload the neighbours' textures (see updatePaintNode).
    if (m_curlSupported) {
        for (auto it = m_images.cbegin(); it != m_images.cend() && int(rd.preload.size()) < kMaxPreload; ++it) {
            if (!cur.contains(it.key()) && !it.value().isNull())
                rd.preload.push_back(it.value());
        }
        const QRectF under = rd.pages[1].visible ? m_rightBox : m_leftBox.isEmpty() ? m_rightBox : m_leftBox;
        rd.preloadRect = QRectF(std::floor(under.center().x()), std::floor(under.center().y()), 1, 1);
    }
}

// ===========================================================================
// Scene graph (render thread, GUI thread blocked)
// ===========================================================================

QSGNode* PageCurlItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data)
{
    Q_UNUSED(data);
    QQuickWindow* win = window();
    if (!win)
        return oldNode;
    const RenderData& rd = *m_pending;
    auto* root = static_cast<BookNode*>(oldNode);
    if (root && (root->turnGroup != nullptr) != rd.gpu) {
        // Curl support changed (graphics API re-evaluated after the scene
        // graph was initialized): rebuild the tree with or without the curl
        // nodes. Deleting the node detaches it and frees its textures.
        delete root;
        root = nullptr;
    }

    if (!root) {
        root = new BookNode;
        if (rd.gpu) {
            root->preloadGroup = new QSGOpacityNode;
            // Practically invisible and drawn below the pages; it only makes
            // the renderer commit (upload) the neighbour textures early.
            root->preloadGroup->setOpacity(0.01);
            root->appendChildNode(root->preloadGroup);
            for (auto& node : root->preload) {
                node = win->createImageNode();
                node->setOwnsTexture(false);
                // Same sampling as the page nodes: both apply it to the shared texture.
                node->setFiltering(QSGTexture::Linear);
                node->setMipmapFiltering(QSGTexture::Linear);
                root->preloadGroup->appendChildNode(node);
            }
        }
        for (auto& node : root->pages) {
            node = win->createImageNode();
            node->setOwnsTexture(false);
            node->setFiltering(QSGTexture::Linear);
            node->setMipmapFiltering(QSGTexture::Linear);
            root->appendChildNode(node);
        }
        for (auto& node : root->spines) {
            node = win->createImageNode();
            node->setOwnsTexture(false);
            node->setFiltering(QSGTexture::Linear);
            root->appendChildNode(node);
        }
        if (rd.gpu) {
            root->turnGroup = new SwitchNode;
            root->foldShadow = makeShadowNode();
            root->curlFront = makeCurlNode();
            root->flapShadow = makeShadowNode();
            root->curlLifted = makeCurlNode();
            root->turnGroup->appendChildNode(root->foldShadow);
            root->turnGroup->appendChildNode(root->curlFront);
            root->turnGroup->appendChildNode(root->flapShadow);
            root->turnGroup->appendChildNode(root->curlLifted);
            root->turnGroup->setVisible(false);
            root->appendChildNode(root->turnGroup);
        }
    }
    const quint64 frame = ++root->frame;

    // Shared helper textures.
    const QRgb paperRgb = rd.paper.isValid() ? rd.paper.rgb() : qRgb(0xFB, 0xF8, 0xF1);
    if (!root->fallback || root->fallbackColor != paperRgb) {
        QImage paper(1, 1, QImage::Format_RGB32);
        paper.fill(paperRgb);
        // Mipmapped like page textures: page nodes use mipmap filtering.
        QSGTexture* t = win->createTextureFromImage(
            paper, QQuickWindow::CreateTextureOptions(QQuickWindow::TextureIsOpaque) | QQuickWindow::TextureHasMipmaps);
        if (t) {
            if (root->fallback)
                root->retired.push_back(root->fallback);
            root->fallback = t;
            root->fallbackColor = paperRgb;
        }
    }
    if (!root->gradient)
        root->gradient = win->createTextureFromImage(makeSpineGradient(), QQuickWindow::TextureHasAlphaChannel);
    if (!root->fallback || !root->gradient) {
        qCWarning(lcRender) << "PageCurlItem: could not create textures";
        return root;
    }

    auto textureFor = [&](const QImage& image) -> QSGTexture* {
        if (image.isNull())
            return root->fallback;
        auto it = root->textures.find(image.cacheKey());
        if (it != root->textures.end()) {
            it->frame = frame;
            return it->texture;
        }
        QQuickWindow::CreateTextureOptions opts = QQuickWindow::TextureHasMipmaps;
        if (!image.hasAlphaChannel())
            opts |= QQuickWindow::TextureIsOpaque;
        QSGTexture* t = win->createTextureFromImage(image, opts);
        if (!t) {
            qCWarning(lcRender) << "PageCurlItem: texture creation failed for image" << image.size();
            return root->fallback;
        }
        t->setFiltering(QSGTexture::Linear);
        t->setMipmapFiltering(QSGTexture::Linear);
        root->textures.insert(image.cacheKey(), BookNode::TextureEntry{t, frame});
        return t;
    };

    auto setImage = [&](QSGImageNode* node, QSGTexture* texture, const QRectF& rect) {
        if (node->texture() != texture)
            node->setTexture(texture);
        node->setSourceRect(QRectF(QPointF(0, 0), texture->textureSize()));
        if (node->rect() != rect)
            node->setRect(rect);
    };

    // Preload (GPU only): neighbour textures drawn 1 px large under a page.
    if (root->preloadGroup) {
        for (int i = 0; i < kMaxPreload; ++i) {
            QSGImageNode* node = root->preload[std::size_t(i)];
            if (i < int(rd.preload.size()))
                setImage(node, textureFor(rd.preload[std::size_t(i)]), rd.preloadRect);
            else
                setImage(node, root->fallback, QRectF());
        }
    }

    // Static pages (every backend).
    for (std::size_t i = 0; i < root->pages.size(); ++i) {
        const RenderData::Page& page = rd.pages[i];
        if (page.visible)
            setImage(root->pages[i], textureFor(page.image), page.rect);
        else
            setImage(root->pages[i], root->fallback, QRectF());
    }
    for (std::size_t i = 0; i < root->spines.size(); ++i) {
        const RenderData::Spine& spine = rd.spines[i];
        QSGImageNode* node = root->spines[i];
        node->setTextureCoordinatesTransform(spine.mirrored ? QSGImageNode::MirrorHorizontally
                                                            : QSGImageNode::NoTransform);
        setImage(node, root->gradient, spine.visible ? spine.rect : QRectF());
    }

    // The turning page.
    if (root->turnGroup) {
        auto* frontMat = static_cast<PageCurlMaterial*>(root->curlFront->material());
        auto* liftedMat = static_cast<PageCurlMaterial*>(root->curlLifted->material());
        if (rd.turnActive && !rd.mesh.empty()) {
            QSGTexture* front = textureFor(rd.front);
            QSGTexture* back = textureFor(rd.back);
            for (PageCurlMaterial* m : {frontMat, liftedMat}) {
                m->setTextures(front, back);
                m->setParams(rd.params);
            }
            fillCurl(root->curlFront, rd.mesh, rd.indices, 0, rd.flatIndexCount);
            fillCurl(root->curlLifted, rd.mesh, rd.indices, rd.flatIndexCount, rd.indices.size());
            root->curlFront->markDirty(QSGNode::DirtyMaterial);
            root->curlLifted->markDirty(QSGNode::DirtyMaterial);
            fillShadow(root->foldShadow, rd.foldVertices, rd.foldIndices);
            fillShadow(root->flapShadow, rd.flapVertices, rd.flapIndices);
            root->turnGroup->setVisible(true);
        } else {
            // Never leave a material pointing at a texture that may be freed.
            for (PageCurlMaterial* m : {frontMat, liftedMat})
                m->setTextures(root->fallback, root->fallback);
            root->turnGroup->setVisible(false);
        }
    }

    // Free textures no longer referenced by this frame (current spread,
    // neighbours, turning pages). Nodes were re-pointed above.
    for (auto it = root->textures.begin(); it != root->textures.end();) {
        if (it->frame != frame) {
            delete it->texture;
            it = root->textures.erase(it);
        } else {
            ++it;
        }
    }
    for (QSGTexture* t : root->retired)
        delete t;
    root->retired.clear();
    return root;
}

// ===========================================================================
// Input
// ===========================================================================

bool PageCurlItem::handlePress(QPointF pos, qint64 timeMs)
{
    if (!m_interactive || !isEnabled() || !m_controller || m_rightBox.isEmpty())
        return false;
    if (!m_gesture.press(pos, timeMs))
        return false;
    m_pressPos = pos;
    return true;
}

void PageCurlItem::handleMove(QPointF pos, qint64 timeMs)
{
    if (!m_gesture.isTracking() || !m_controller)
        return;
    const GestureController::Intent intent = m_gesture.move(pos, timeMs);
    const TurnDirection dir = m_gesture.dragDirection();
    if (intent == GestureController::Intent::DragForward || intent == GestureController::Intent::DragBackward) {
        setKeepMouseGrab(true);
        setKeepTouchGrab(true);
        m_peekTimer.stop();
        m_peeking = false;
        m_peekAmount = 0;
        m_peekTarget = 0;
        if (m_controller->instant() || !m_curlSupported) {
            // No visible curl: a drag is a swipe that turns immediately.
            if (!m_controller->requestTurn(dir))
                emit blockedTurn(dir);
            return;
        }
        const GrabCorner corner = m_gesture.grabCorner();
        QPointF start = toModelNormalized(m_pressPos, dir);
        if (corner == GrabCorner::Edge)
            start.setY(m_gesture.grabY());
        if (m_controller->beginDrag(dir, corner, start)) {
            m_controller->updateDrag(toModelNormalized(pos, dir));
        } else if (!m_controller->isBusy() && !m_controller->canTurn(dir)) {
            emit blockedTurn(dir);
        }
        return;
    }
    if (m_gesture.isDragging() && m_controller->state() == AnimationController::State::Dragging)
        m_controller->updateDrag(toModelNormalized(pos, dir));
}

void PageCurlItem::handleRelease(QPointF pos, qint64 timeMs)
{
    if (!m_gesture.isTracking())
        return;
    const TurnDirection dir = m_gesture.dragDirection();
    const GestureController::Intent intent = m_gesture.release(pos, timeMs);
    setKeepMouseGrab(false);
    setKeepTouchGrab(false);
    if (!m_controller)
        return;
    if (m_gesture.wasDragging()) {
        if (m_controller->state() == AnimationController::State::Dragging) {
            const qreal w = std::max<qreal>(m_rightBox.width(), 1.0);
            m_controller->endDrag(m_gesture.velocity().x() / w);
        }
        return;
    }
    if (intent == GestureController::Intent::ClickForward || intent == GestureController::Intent::ClickBackward) {
        const TurnDirection clickDir =
            intent == GestureController::Intent::ClickForward ? TurnDirection::Forward : TurnDirection::Backward;
        if (!m_controller->requestTurn(clickDir))
            emit blockedTurn(clickDir);
    }
    Q_UNUSED(dir);
}

void PageCurlItem::handleCancel()
{
    const bool wasDragging = m_gesture.isDragging();
    m_gesture.reset();
    m_touchId = -1;
    setKeepMouseGrab(false);
    setKeepTouchGrab(false);
    if (wasDragging && m_controller && m_controller->state() == AnimationController::State::Dragging)
        m_controller->cancel();
}

void PageCurlItem::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || !handlePress(event->position(), qint64(event->timestamp()))) {
        event->ignore();
        return;
    }
    event->accept();
}

void PageCurlItem::mouseMoveEvent(QMouseEvent* event)
{
    handleMove(event->position(), qint64(event->timestamp()));
    event->accept();
}

void PageCurlItem::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }
    handleRelease(event->position(), qint64(event->timestamp()));
    updateHover(event->position());
    event->accept();
}

void PageCurlItem::mouseUngrabEvent()
{
    handleCancel();
}

void PageCurlItem::touchEvent(QTouchEvent* event)
{
    const QList<QEventPoint>& points = event->points();
    switch (event->type()) {
    case QEvent::TouchBegin:
        if (points.size() != 1 || !handlePress(points.first().position(), qint64(event->timestamp()))) {
            event->ignore();
            return;
        }
        m_touchId = points.first().id();
        event->accept();
        return;
    case QEvent::TouchUpdate:
        if (m_touchId < 0) {
            event->ignore();
            return;
        }
        if (points.size() > 1) {
            // A second finger: this is a pinch, not a page turn.
            handleCancel();
            event->ignore();
            return;
        }
        for (const QEventPoint& p : points) {
            if (p.id() == m_touchId) {
                if (p.state() == QEventPoint::Released)
                    handleRelease(p.position(), qint64(event->timestamp()));
                else
                    handleMove(p.position(), qint64(event->timestamp()));
            }
        }
        event->accept();
        return;
    case QEvent::TouchEnd:
        for (const QEventPoint& p : points) {
            if (p.id() == m_touchId)
                handleRelease(p.position(), qint64(event->timestamp()));
        }
        m_touchId = -1;
        event->accept();
        return;
    case QEvent::TouchCancel:
        handleCancel();
        event->accept();
        return;
    default:
        event->ignore();
        return;
    }
}

void PageCurlItem::touchUngrabEvent()
{
    handleCancel();
}

// ===========================================================================
// Hover peek
// ===========================================================================

void PageCurlItem::updateHover(QPointF pos)
{
    TurnDirection dir = TurnDirection::Forward;
    GrabCorner corner = GrabCorner::Bottom;
    const bool eligible = m_interactive && isEnabled() && m_curlSupported && m_controller
        && !m_controller->instant() && !m_controller->isBusy() && !m_gesture.isTracking();
    bool hit = eligible && m_gesture.hitCorner(pos, &dir, &corner) && m_controller->canTurn(dir);
    // A single page has nothing to its left to peek at.
    if (hit && !m_doublePage && dir == TurnDirection::Backward)
        hit = false;

    if (hit) {
        if (!m_hoverCursor) {
            setCursor(Qt::PointingHandCursor);
            m_hoverCursor = true;
        }
        if (m_peekAmount > 1e-4 && (dir != m_peekDirection || corner != m_peekCorner)) {
            // Switched corners: restart the peek from flat.
            m_peekAmount = 0;
        }
        m_peekDirection = dir;
        m_peekCorner = corner;
        m_peeking = true;
        setPeekTarget(kPeekAmount);
    } else {
        if (m_hoverCursor) {
            unsetCursor();
            m_hoverCursor = false;
        }
        setPeekTarget(0);
    }
}

void PageCurlItem::hoverMoveEvent(QHoverEvent* event)
{
    updateHover(event->position());
    event->ignore(); // let overlays (links) see hovers too
}

void PageCurlItem::hoverLeaveEvent(QHoverEvent* event)
{
    if (m_hoverCursor) {
        unsetCursor();
        m_hoverCursor = false;
    }
    setPeekTarget(0);
    event->ignore();
}

void PageCurlItem::setPeekTarget(qreal target)
{
    if (target <= 0 && m_peekAmount <= 0) {
        m_peekTarget = 0;
        m_peeking = false;
        m_peekTimer.stop();
        return;
    }
    if (qFuzzyCompare(target + 1, m_peekTarget + 1) && (m_peekTimer.isActive() || qFuzzyCompare(target + 1, m_peekAmount + 1)))
        return;
    m_peekTarget = target;
    if (!m_peekTimer.isActive()) {
        m_peekClock.start();
        m_peekTimer.start();
    }
}

void PageCurlItem::onPeekTick()
{
    const qreal dt = std::clamp<qreal>(qreal(m_peekClock.restart()), 0, 100);
    const qreal k = 1.0 - std::exp(-dt / kPeekTimeConstantMs);
    m_peekAmount += (m_peekTarget - m_peekAmount) * k;
    if (std::abs(m_peekTarget - m_peekAmount) < 5e-4) {
        m_peekAmount = m_peekTarget;
        m_peekTimer.stop();
        if (m_peekAmount <= 0)
            m_peeking = false;
    }
    scheduleRebuild();
}

} // namespace flipx
