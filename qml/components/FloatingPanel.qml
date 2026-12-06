import QtQuick
import QtQuick.Effects

// Raised card used for the reader's side panels: surface colour, hairline
// border and a soft RectangularShadow. Slides in from `edge` ("left" or
// "right") when `open` becomes true; content goes into the default property.
FocusScope {
    id: panel

    property bool open: false
    property string edge: "left"
    property real slideDistance: 28
    default property alias content: body.data

    readonly property bool shown: opacity > 0.01

    opacity: open ? 1 : 0
    visible: shown
    enabled: open
    Behavior on opacity { NumberAnimation { duration: Theme.durationNormal; easing.type: Easing.OutCubic } }

    transform: Translate {
        x: panel.open ? 0 : (panel.edge === "left" ? -panel.slideDistance : panel.slideDistance)
        Behavior on x { NumberAnimation { duration: Theme.durationSlow; easing.type: Easing.OutCubic } }
    }

    RectangularShadow {
        anchors.fill: card
        radius: card.radius
        blur: 28
        spread: 0
        offset: Qt.vector2d(0, 8)
        color: Theme.alpha(Theme.shadow, Theme.shadowOpacity * 0.9)
    }

    Rectangle {
        id: card
        anchors.fill: parent
        radius: Theme.radiusL
        color: Theme.surface
        border.width: 1
        border.color: Theme.border
    }

    Item {
        id: body
        anchors.fill: parent
        clip: true
    }

    // Swallow clicks on empty panel areas so they never reach the page below.
    MouseArea {
        anchors.fill: parent
        z: -1
        acceptedButtons: Qt.AllButtons
        onWheel: (wheel) => wheel.accepted = true
    }
}
