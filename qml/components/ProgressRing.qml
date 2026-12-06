import QtQuick

// Circular reading-progress indicator with the percentage in the middle.
Item {
    id: ring

    property real progress: 0          // 0..1
    property real lineWidth: 3
    property color trackColor: Theme.alpha(Theme.textMuted, 0.25)
    property color fillColor: Theme.accent
    property bool showLabel: true

    implicitWidth: 36
    implicitHeight: 36

    Accessible.role: Accessible.ProgressBar
    Accessible.name: qsTr("Reading progress %1").arg(UiState.percentText(progress))

    onProgressChanged: canvas.requestPaint()
    onFillColorChanged: canvas.requestPaint()
    onTrackColorChanged: canvas.requestPaint()

    Canvas {
        id: canvas
        anchors.fill: parent
        antialiasing: true
        renderStrategy: Canvas.Cooperative
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const r = Math.min(width, height) / 2 - ring.lineWidth / 2
            const cx = width / 2
            const cy = height / 2
            ctx.lineWidth = ring.lineWidth
            ctx.lineCap = "round"
            ctx.strokeStyle = ring.trackColor
            ctx.beginPath()
            ctx.arc(cx, cy, r, 0, 2 * Math.PI)
            ctx.stroke()
            const p = Math.max(0, Math.min(1, ring.progress))
            if (p > 0) {
                ctx.strokeStyle = ring.fillColor
                ctx.beginPath()
                ctx.arc(cx, cy, r, -Math.PI / 2, -Math.PI / 2 + p * 2 * Math.PI)
                ctx.stroke()
            }
        }
    }

    Text {
        visible: ring.showLabel
        anchors.centerIn: parent
        // "6%", not "6": next to "Page 1 of 16" a bare number reads as a page.
        text: UiState.percentText(ring.progress)
        font.family: Theme.uiFamily
        font.pixelSize: Math.max(9, ring.height * 0.25)
        font.weight: Font.DemiBold
        color: Theme.textSecondary
    }
}
