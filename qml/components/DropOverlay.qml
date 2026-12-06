import QtQuick

// Shown while PDFs/folders are dragged over the window: dims the screen and
// draws a dashed "drop here" frame.
Item {
    id: overlay

    property bool active: false
    property string text: qsTr("Drop to add to your library")
    property string hint: qsTr("PDF files and folders of PDFs")

    opacity: active ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Theme.durationNormal } }

    Rectangle {
        anchors.fill: parent
        color: Theme.alpha(Theme.background, 0.86)
    }

    Rectangle {
        id: frame
        anchors.fill: parent
        anchors.margins: Theme.spacingXL
        radius: Theme.radiusXL
        color: Theme.alpha(Theme.accent, 0.06)
        border.width: 0
        scale: overlay.active ? 1 : 0.98
        Behavior on scale { NumberAnimation { duration: Theme.durationSlow; easing.type: Easing.OutCubic } }

        Canvas {
            id: dash
            anchors.fill: parent
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            property color strokeColor: Theme.accent
            onStrokeColorChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const r = Theme.radiusXL
                const w = width - 2
                const h = height - 2
                ctx.lineWidth = 2
                ctx.strokeStyle = strokeColor
                ctx.setLineDash([8, 6])
                ctx.beginPath()
                ctx.moveTo(1 + r, 1)
                ctx.lineTo(1 + w - r, 1)
                ctx.arcTo(1 + w, 1, 1 + w, 1 + r, r)
                ctx.lineTo(1 + w, 1 + h - r)
                ctx.arcTo(1 + w, 1 + h, 1 + w - r, 1 + h, r)
                ctx.lineTo(1 + r, 1 + h)
                ctx.arcTo(1, 1 + h, 1, 1 + h - r, r)
                ctx.lineTo(1, 1 + r)
                ctx.arcTo(1, 1, 1 + r, 1, r)
                ctx.closePath()
                ctx.stroke()
            }
        }

        Column {
            anchors.centerIn: parent
            spacing: Theme.spacingM
            Rectangle {
                width: 84
                height: 84
                radius: 42
                color: Theme.accentSoft
                anchors.horizontalCenter: parent.horizontalCenter
                Icon {
                    anchors.centerIn: parent
                    name: "import"
                    size: 36
                    color: Theme.accentInk
                }
            }
            Text {
                text: overlay.text
                anchors.horizontalCenter: parent.horizontalCenter
                font.family: Theme.serifFamily
                font.pixelSize: Theme.fontDisplay
                color: Theme.textPrimary
            }
            Text {
                text: overlay.hint
                anchors.horizontalCenter: parent.horizontalCenter
                font.family: Theme.uiFamily
                font.pixelSize: Theme.fontBase
                color: Theme.textSecondary
            }
        }
    }
}
