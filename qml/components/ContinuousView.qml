pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Effects
import FlipX.Backend

// Continuous (scrolling) layout: a ListView of page images rendered by the
// "flipx" image provider (Reader.thumbnailUrl(page, widthPx)), each with the
// exact aspect ratio of the page, a paper background, optional shadow and a
// PageOverlay for search highlights, links and selection.
//
// Zoom follows ZoomController semantics: fit-page shows a whole page in the
// viewport, fit-width fills the width, custom factors are relative to
// fit-page. The page at the viewport centre is reported with
// Reader.setContinuousPage(); Reader.scrollToPageRequested scrolls back.
FocusScope {
    id: view

    property bool selectionMode: false
    signal selectionModeRequested(bool on)

    readonly property real pad: Theme.spacingXL

    // Re-evaluates page metrics when the document or the rotation changes.
    function aspectOf(page, rotation, open) {
        if (!open || page < 0 || rotation < 0)
            return 1.414
        const a = Reader.pageAspect(page)
        return a > 0 && isFinite(a) ? a : 1.414
    }
    function pointsWidthOf(page, rotation, open) {
        if (!open || page < 0 || rotation < 0)
            return 612
        const s = Reader.pageSizePoints(page)
        return s.width > 0 ? s.width : 612
    }
    function pageUrl(page, widthPx, rotation) {
        return rotation >= 0 && widthPx > 0 ? Reader.thumbnailUrl(page, widthPx) : ""
    }

    // Page 0 sets the scale so scrolling never changes the page width.
    readonly property int referencePage: 0
    readonly property real referenceAspect: aspectOf(referencePage, Reader.rotation, Reader.documentOpen)
    readonly property real referencePoints: pointsWidthOf(referencePage, Reader.rotation, Reader.documentOpen)

    readonly property real availWidth: Math.max(1, list.width - 2 * pad)
    readonly property real availHeight: Math.max(1, list.height - 2 * pad)
    readonly property real fitPageWidth: Math.max(1, Math.min(availWidth, availHeight / referenceAspect))
    readonly property real factor: {
        const mode = Reader.zoom.mode
        if (mode === "fitWidth")
            return availWidth / fitPageWidth
        if (mode === "custom")
            return Reader.zoom.factor
        return 1.0
    }
    readonly property real pageWidth: Math.round(fitPageWidth * factor)
    readonly property real contentScale: pageWidth / referencePoints
    readonly property int zoomPercent: Math.round(contentScale / (96 / 72) * 100)
    readonly property bool zoomed: pageWidth > availWidth + 0.5
    // Requested render width, quantized so small resizes reuse images.
    readonly property int requestWidth: Math.min(4096, Math.ceil(pageWidth * Screen.devicePixelRatio / 64) * 64)

    // ---- zoom commands -------------------------------------------------------
    readonly property var steps: [0.25, 0.33, 0.5, 0.67, 0.75, 0.9, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0, 4.0, 5.0, 6.0]
    function clampFactor(f) { return Math.max(0.25, Math.min(6.0, f)) }

    function setFactorAt(f, px, py) {
        const idx = list.indexAt(list.contentX + px, list.contentY + py)
        const before = idx >= 0 ? list.itemAtIndex(idx) : null
        const frac = before ? (list.contentY + py - before.y) / Math.max(1, before.height) : 0
        const rx = list.contentWidth > 0 ? (list.contentX + px) / list.contentWidth : 0.5
        Reader.zoom.setFactor(clampFactor(f))
        list.forceLayout()
        if (idx >= 0) {
            list.positionViewAtIndex(idx, ListView.Beginning)
            const after = list.itemAtIndex(idx)
            if (after)
                list.contentY = after.y + frac * after.height - py
            list.returnToBounds()
        }
        list.contentX = Math.max(0, Math.min(list.contentWidth - list.width, rx * list.contentWidth - px))
    }
    function zoomIn() {
        for (let i = 0; i < steps.length; ++i) {
            if (steps[i] > factor * 1.01) {
                setFactorAt(steps[i], list.width / 2, list.height / 2)
                return
            }
        }
    }
    function zoomOut() {
        for (let i = steps.length - 1; i >= 0; --i) {
            if (steps[i] < factor * 0.99) {
                setFactorAt(steps[i], list.width / 2, list.height / 2)
                return
            }
        }
    }
    function setPercent(percent) {
        const targetWidth = percent / 100 * (96 / 72) * referencePoints
        setFactorAt(targetWidth / fitPageWidth, list.width / 2, list.height / 2)
    }
    function fitPage() { Reader.zoom.fitPage() }
    function fitWidth() { Reader.zoom.fitWidth() }

    // ---- position ------------------------------------------------------------
    property bool positioning: false

    function scrollToPage(page) {
        if (page < 0 || page >= list.count)
            return
        positioning = true
        list.positionViewAtIndex(page, ListView.Beginning)
        list.contentY = Math.max(list.originY, list.contentY - Theme.spacingL)
        positioning = false
    }

    // Page the view must show once it has a size and its delegates are laid
    // out. While set, the view does not report its own centre page, so an
    // early resize cannot overwrite the reading position (e.g. with page 1
    // when switching into continuous mode). Cleared after a short settle or
    // as soon as the user scrolls.
    property int pendingPage: -1

    function requestPosition(page) {
        pendingPage = page
        applyPendingPosition()
    }
    function applyPendingPosition() {
        if (positioning || pendingPage < 0 || list.width <= 0 || list.height <= 0 || list.count === 0)
            return
        scrollToPage(Math.min(pendingPage, list.count - 1))
        settleTimer.restart()
    }

    function reportCentre() {
        if (!Reader.documentOpen || list.count === 0 || pendingPage >= 0)
            return
        const cx = list.contentX + list.width / 2
        const cy = list.contentY + list.height / 2
        let idx = list.indexAt(cx, cy)
        if (idx < 0)
            idx = list.indexAt(cx, cy + list.spacing + 1)
        if (idx >= 0 && idx !== Reader.currentPage)
            Reader.setContinuousPage(idx)
    }

    Connections {
        target: Reader
        function onScrollToPageRequested(page) { view.requestPosition(page) }
        function onDocumentOpened() { view.requestPosition(Reader.currentPage) }
    }

    Timer {
        id: settleTimer
        interval: 250
        onTriggered: {
            if (view.pendingPage >= 0) {
                view.scrollToPage(Math.min(view.pendingPage, list.count - 1))
                view.pendingPage = -1
            }
        }
    }

    Timer {
        id: reportTimer
        interval: 80
        onTriggered: view.reportCentre()
    }

    Component.onCompleted: requestPosition(Reader.currentPage)

    ListView {
        id: list
        anchors.fill: parent
        model: Reader.documentOpen ? Reader.pageCount : 0
        spacing: Settings.pageSpacing
        clip: true
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.AutoFlickIfNeeded
        contentWidth: Math.max(width, view.pageWidth + 2 * view.pad)
        cacheBuffer: Math.max(0, Math.round(height * (Settings.backgroundPrerender ? Math.max(1, Settings.prerenderDistance) : 0.5)))
        maximumFlickVelocity: 5000

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Pages")

        ScrollBar.vertical: FlxScrollBar {}
        ScrollBar.horizontal: FlxScrollBar {}

        header: Item { width: 1; height: view.pad }
        footer: Item { width: 1; height: view.pad }

        onContentYChanged: {
            if (!view.positioning && view.pendingPage < 0)
                reportTimer.restart()
        }
        onHeightChanged: view.pendingPage >= 0 ? view.applyPendingPosition() : reportTimer.restart()
        onWidthChanged: view.applyPendingPosition()
        onCountChanged: view.applyPendingPosition()
        onContentHeightChanged: view.applyPendingPosition()
        onMovementStarted: view.pendingPage = -1

        delegate: Item {
            id: pageItem
            required property int index

            readonly property real aspect: view.aspectOf(index, Reader.rotation, Reader.documentOpen)

            width: list.contentWidth
            height: Math.round(view.pageWidth * aspect)

            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("Page %1").arg(index + 1)

            RectangularShadow {
                visible: Settings.pageShadows
                anchors.fill: paper
                offset: Qt.vector2d(0, 3)
                blur: 14
                color: Theme.alpha(Theme.shadow, Theme.shadowOpacity * 0.8)
            }

            Rectangle {
                id: paper
                x: Math.round((pageItem.width - view.pageWidth) / 2)
                width: view.pageWidth
                height: pageItem.height
                color: Theme.paper

                Image {
                    id: pageImage
                    anchors.fill: parent
                    source: view.pageUrl(pageItem.index, view.requestWidth, Reader.rotation)
                    sourceSize.width: view.requestWidth
                    asynchronous: true
                    retainWhileLoading: true
                    cache: false
                    smooth: true
                    mipmap: false
                    fillMode: Image.Stretch
                    opacity: status === Image.Ready ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Theme.durationFast } }
                }

                LoadingIndicator {
                    anchors.centerIn: parent
                    width: 28
                    height: 28
                    visible: pageImage.status === Image.Loading && pageImage.opacity < 1
                    color: Theme.alpha(Theme.accent, 0.7)
                }

                Text {
                    anchors.centerIn: parent
                    visible: pageImage.status === Image.Error
                    text: qsTr("Page %1 could not be rendered").arg(pageItem.index + 1)
                    font.family: Theme.uiFamily
                    font.pixelSize: Theme.fontM
                    color: "#6F6558"
                }

                PageOverlay {
                    anchors.fill: parent
                    page: pageItem.index
                    selectionMode: view.selectionMode
                    onSelectionModeRequested: (on) => view.selectionModeRequested(on)
                }
            }
        }
    }

    // Ctrl+wheel zooms around the pointer; plain wheel scrolls the list.
    MouseArea {
        anchors.fill: list
        acceptedButtons: Qt.NoButton
        onWheel: (wheel) => {
            if (wheel.modifiers & Qt.ControlModifier) {
                const notches = wheel.angleDelta.y / 120
                if (notches !== 0)
                    view.setFactorAt(view.factor * Math.pow(1.18, notches), wheel.x, wheel.y)
                wheel.accepted = true
            } else {
                wheel.accepted = false
            }
        }
    }
}
