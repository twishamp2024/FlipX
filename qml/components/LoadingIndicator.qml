import QtQuick

// Calm spinning arc (rotation runs on the render thread via RotationAnimator).
Item {
    id: spinner

    property color color: Theme.accent
    property real lineWidth: Math.max(2, width / 14)
    property bool running: visible

    implicitWidth: 32
    implicitHeight: 32

    Accessible.role: Accessible.Animation
    Accessible.name: qsTr("Loading")

    onColorChanged: arc.requestPaint()

    Canvas {
        id: arc
        anchors.fill: parent
        antialiasing: true
        onWidthChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const r = Math.min(width, height) / 2 - spinner.lineWidth
            ctx.lineWidth = spinner.lineWidth
            ctx.lineCap = "round"
            ctx.strokeStyle = Theme.alpha(spinner.color, 0.18)
            ctx.beginPath()
            ctx.arc(width / 2, height / 2, r, 0, 2 * Math.PI)
            ctx.stroke()
            ctx.strokeStyle = spinner.color
            ctx.beginPath()
            ctx.arc(width / 2, height / 2, r, 0, Math.PI * 0.6)
            ctx.stroke()
        }

        RotationAnimator on rotation {
            running: spinner.running
            from: 0
            to: 360
            duration: 1000
            loops: Animation.Infinite
        }
    }
}
