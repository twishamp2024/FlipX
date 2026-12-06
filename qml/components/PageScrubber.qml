import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Effects
import FlipX.Backend

// Slim progress slider for scrubbing through the book. While dragging (or
// hovering) a floating preview shows the page thumbnail and number; the
// jump happens on release so scrubbing never floods the renderer.
FlxSlider {
    id: control

    readonly property int pageCount: Math.max(0, Reader.pageCount)
    readonly property int previewPage: {
        if (pressed)
            return Math.round(value)
        if (hoverTracker.hovered && pageCount > 0)
            return Math.max(0, Math.min(pageCount - 1, Math.round(hoverFraction * (pageCount - 1))))
        return -1
    }
    property real hoverFraction: 0

    function pageThumb(page, rotation) {
        return rotation >= 0 && page >= 0 ? Reader.thumbnailUrl(page, 160) : ""
    }

    from: 0
    to: Math.max(1, pageCount - 1)
    stepSize: 1
    snapMode: Slider.SnapAlways
    enabled: Reader.documentOpen && pageCount > 1
    trackHeight: hoverTracker.hovered || pressed ? 5 : 3
    accessibleName: qsTr("Reading position")
    Accessible.description: qsTr("Page %1 of %2").arg(Math.round(value) + 1).arg(pageCount)

    Behavior on trackHeight { NumberAnimation { duration: Theme.durationFast } }

    // Follow the reader unless the user is holding the handle.
    Binding on value {
        when: !control.pressed
        value: Math.max(0, Reader.currentPage)
        restoreMode: Binding.RestoreNone
    }

    onMoved: {
        // Keyboard steps navigate immediately; pointer drags wait for release.
        if (!pressed)
            Reader.goToPage(Math.round(value), true)
    }
    onPressedChanged: {
        if (!pressed && Math.round(value) !== Reader.currentPage)
            Reader.goToPage(Math.round(value), true)
    }

    HoverHandler {
        id: hoverTracker
        onPointChanged: {
            const w = control.availableWidth
            if (w > 0)
                control.hoverFraction = Math.max(0, Math.min(1, (point.position.x - control.leftPadding) / w))
        }
    }

    // ---- preview bubble ----------------------------------------------------
    Item {
        id: bubble
        readonly property real fraction: control.pageCount > 1 ? control.previewPage / (control.pageCount - 1) : 0
        readonly property real aspect: control.previewPage >= 0 && Reader.documentOpen ? Math.max(0.3, Math.min(3, Reader.pageAspect(control.previewPage))) : 1.41
        width: 116
        height: Math.min(200, Math.round(100 * aspect)) + 38
        x: Math.max(0, Math.min(control.width - width,
                                control.leftPadding + fraction * control.availableWidth - width / 2))
        y: -height - 12
        opacity: control.previewPage >= 0 && control.enabled ? 1 : 0
        visible: opacity > 0.01
        z: 10
        Behavior on opacity { NumberAnimation { duration: Theme.durationFast } }

        RectangularShadow {
            anchors.fill: bubbleCard
            radius: bubbleCard.radius
            blur: 18
            offset: Qt.vector2d(0, 6)
            color: Theme.alpha(Theme.shadow, Theme.shadowOpacity)
        }
        Rectangle {
            id: bubbleCard
            anchors.fill: parent
            radius: Theme.radiusM
            color: Theme.surfaceRaised
            border.width: 1
            border.color: Theme.border
        }
        Rectangle {
            id: thumbFrame
            x: 8
            y: 8
            width: parent.width - 16
            height: parent.height - 38
            color: Theme.paper
            border.width: 1
            border.color: Theme.border
            Image {
                anchors.fill: parent
                anchors.margins: 1
                source: control.pageThumb(control.previewPage, Reader.rotation)
                sourceSize.width: 160
                asynchronous: true
                retainWhileLoading: true
                fillMode: Image.PreserveAspectFit
                smooth: true
            }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 8
            text: qsTr("Page %1").arg(control.previewPage + 1)
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontS
            font.weight: Font.DemiBold
            font.features: { "tnum": 1 }
            color: Theme.textPrimary
        }
    }
}
