pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import FlipX.Backend

// The book itself (single / double page layouts): a Flickable for zoom and
// pan that contains the PageCurlItem plus one PageOverlay per visible page.
//
// Zoom: ZoomController's `factor` is relative to fit-page. Because the
// controller is not told the viewport size from QML (setViewport is not
// invokable), the fit-page / fit-width scales are computed here from the
// real viewport and Reader.spreadSizePoints(); custom zoom uses
// Reader.zoom.factor directly. The PageCurlItem is sized to
// max(viewport, scaled spread) so it never letterboxes inside a zoomed area,
// and letterboxes itself (centred book) when the spread is smaller.
FocusScope {
    id: view

    property bool selectionMode: false
    signal selectionModeRequested(bool on)

    readonly property bool curlSupported: pageCurl.curlSupported
    readonly property real pad: Theme.spacingXL

    // ---- geometry ----------------------------------------------------------
    property int spreadRevision: 0
    Connections {
        target: Reader
        function onCurrentPageChanged() { view.spreadRevision += 1 }
        function onLayoutModeChanged() { view.spreadRevision += 1 }
        function onRotationChanged() { view.spreadRevision += 1 }
        function onDocumentChanged() { view.spreadRevision += 1 }
    }
    function fetchSpread(revision) {
        return revision >= 0 && Reader.documentOpen ? Reader.spreadSizePoints() : Qt.size(0, 0)
    }
    readonly property size spreadPts: fetchSpread(spreadRevision)
    readonly property bool hasSpread: spreadPts.width > 0 && spreadPts.height > 0

    readonly property real availWidth: Math.max(1, flick.width - 2 * pad)
    readonly property real availHeight: Math.max(1, flick.height - 2 * pad)
    readonly property real fitPageScale: hasSpread ? Math.min(availWidth / spreadPts.width, availHeight / spreadPts.height) : 1
    readonly property real fitWidthScale: hasSpread ? availWidth / spreadPts.width : 1
    readonly property real factor: {
        const mode = Reader.zoom.mode
        if (mode === "fitWidth")
            return fitWidthScale / fitPageScale
        if (mode === "custom")
            return Reader.zoom.factor
        return 1.0
    }
    readonly property real contentScale: fitPageScale * factor
    readonly property real bookWidth: hasSpread ? spreadPts.width * contentScale : availWidth
    readonly property real bookHeight: hasSpread ? spreadPts.height * contentScale : availHeight
    readonly property bool zoomed: bookWidth > availWidth + 0.5 || bookHeight > availHeight + 0.5
    // Relative to actual size (1 pt shown as 96/72 logical px), like ZoomController.percent.
    readonly property int zoomPercent: Math.round(contentScale / (96 / 72) * 100)

    // ---- zoom commands (used by the toolbar, shortcuts and Ctrl+wheel) -----
    readonly property var steps: [0.25, 0.33, 0.5, 0.67, 0.75, 0.9, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0, 4.0, 5.0, 6.0]

    function clampFactor(f) { return Math.max(0.25, Math.min(6.0, f)) }

    function setFactorAt(f, px, py) {
        const rx = flick.contentWidth > 0 ? (flick.contentX + px) / flick.contentWidth : 0.5
        const ry = flick.contentHeight > 0 ? (flick.contentY + py) / flick.contentHeight : 0.5
        Reader.zoom.setFactor(clampFactor(f))
        flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, rx * flick.contentWidth - px))
        flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, ry * flick.contentHeight - py))
    }
    function zoomIn() {
        for (let i = 0; i < steps.length; ++i) {
            if (steps[i] > factor * 1.01) {
                setFactorAt(steps[i], flick.width / 2, flick.height / 2)
                return
            }
        }
    }
    function zoomOut() {
        for (let i = steps.length - 1; i >= 0; --i) {
            if (steps[i] < factor * 0.99) {
                setFactorAt(steps[i], flick.width / 2, flick.height / 2)
                return
            }
        }
    }
    function setPercent(percent) {
        const target = percent / 100 * (96 / 72)
        setFactorAt(target / fitPageScale, flick.width / 2, flick.height / 2)
    }
    function fitPage() { Reader.zoom.fitPage() }
    function fitWidth() { Reader.zoom.fitWidth() }

    function syncCurl() { Reader.curlAvailable = pageCurl.curlSupported }

    // Give the backend the real viewport when the integration exposes it.
    function pushViewport() {
        if (typeof Reader.zoom.setViewport === "function")
            Reader.zoom.setViewport(Qt.size(availWidth, availHeight))
    }
    onAvailWidthChanged: pushViewport()
    onAvailHeightChanged: pushViewport()

    // After a page change while zoomed, start at the top (or at the bottom
    // when the wheel moved backwards past the top edge).
    property bool scrollToEndAfterTurn: false
    Connections {
        target: Reader
        function onCurrentPageChanged() {
            if (!view.zoomed)
                return
            flick.contentY = view.scrollToEndAfterTurn ? Math.max(0, flick.contentHeight - flick.height) : 0
            view.scrollToEndAfterTurn = false
        }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: container.width
        contentHeight: container.height
        clip: true
        interactive: view.zoomed && !view.selectionMode
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.AutoFlickIfNeeded
        pixelAligned: true

        ScrollBar.vertical: FlxScrollBar {}
        ScrollBar.horizontal: FlxScrollBar {}

        Item {
            id: container
            width: Math.max(flick.width, pageCurl.width + 2 * view.pad)
            height: Math.max(flick.height, pageCurl.height + 2 * view.pad)

            HoverHandler {
                enabled: flick.interactive
                cursorShape: flick.dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            }

            PageCurlItem {
                id: pageCurl
                x: Math.round((container.width - width) / 2)
                y: Math.round((container.height - height) / 2)
                width: Math.max(view.availWidth, view.bookWidth)
                height: Math.max(view.availHeight, view.bookHeight)

                source: Reader.pageSource
                controller: Reader.animation
                doublePage: Reader.layoutMode === "double"
                paperColor: Theme.paper
                pageShadows: Settings.pageShadows
                quality: Settings.animationQuality
                dragToTurn: Settings.dragToTurn
                cornerInteraction: Settings.cornerInteraction
                cornerSize: Settings.cornerSize
                interactive: !view.zoomed && !view.selectionMode

                Accessible.role: Accessible.Graphic
                Accessible.name: Reader.secondVisiblePage >= 0 && Reader.firstVisiblePage >= 0
                                 ? qsTr("Pages %1 and %2").arg(Reader.firstVisiblePage + 1).arg(Reader.secondVisiblePage + 1)
                                 : qsTr("Page %1").arg(Math.max(Reader.firstVisiblePage, Reader.secondVisiblePage) + 1)

                onCurlSupportedChanged: view.syncCurl()
                Component.onCompleted: view.syncCurl()

                onBlockedTurn: (direction) => {
                    if (direction === Turn.Forward)
                        UiState.toast(qsTr("You have reached the end of the book"), "info")
                    else
                        UiState.toast(qsTr("This is the first page"), "info")
                }

                PageOverlay {
                    x: pageCurl.firstPageRect.x
                    y: pageCurl.firstPageRect.y
                    width: pageCurl.firstPageRect.width
                    height: pageCurl.firstPageRect.height
                    page: Reader.firstVisiblePage
                    selectionMode: view.selectionMode
                    suppressed: Reader.animation.busy
                    onSelectionModeRequested: (on) => view.selectionModeRequested(on)
                }
                PageOverlay {
                    x: pageCurl.secondPageRect.x
                    y: pageCurl.secondPageRect.y
                    width: pageCurl.secondPageRect.width
                    height: pageCurl.secondPageRect.height
                    page: Reader.layoutMode === "double" ? Reader.secondVisiblePage : -1
                    selectionMode: view.selectionMode
                    suppressed: Reader.animation.busy
                    onSelectionModeRequested: (on) => view.selectionModeRequested(on)
                }
            }
        }
    }

    // Wheel: Ctrl zooms around the pointer; without Ctrl it turns pages when
    // the whole spread is visible, or scrolls (and turns at the edges) when
    // zoomed in. acceptedButtons is NoButton so clicks reach the pages.
    MouseArea {
        id: wheelArea
        anchors.fill: flick
        acceptedButtons: Qt.NoButton
        property real accumulated: 0

        Timer {
            id: wheelCooldown
            interval: 220
        }

        onWheel: (wheel) => {
            if (wheel.modifiers & Qt.ControlModifier) {
                const notches = wheel.angleDelta.y / 120
                if (notches !== 0)
                    view.setFactorAt(view.factor * Math.pow(1.18, notches), wheel.x, wheel.y)
                wheel.accepted = true
                return
            }
            const delta = Math.abs(wheel.angleDelta.y) >= Math.abs(wheel.angleDelta.x)
                          ? wheel.angleDelta.y : wheel.angleDelta.x
            if (view.zoomed) {
                const down = delta < 0
                const atEdge = down ? flick.atYEnd : flick.atYBeginning
                if (!atEdge || delta === 0) {
                    wheelArea.accumulated = 0
                    wheel.accepted = false      // let the Flickable scroll
                    return
                }
            }
            wheel.accepted = true
            if (wheelCooldown.running)
                return
            wheelArea.accumulated += delta
            if (Math.abs(wheelArea.accumulated) < 100)
                return
            const forward = wheelArea.accumulated < 0
            wheelArea.accumulated = 0
            wheelCooldown.restart()
            if (forward) {
                Reader.next()
            } else {
                view.scrollToEndAfterTurn = view.zoomed
                Reader.previous()
            }
        }
    }
}
