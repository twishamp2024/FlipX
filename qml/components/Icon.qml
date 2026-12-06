import QtQuick
import QtQuick.Effects

// Monochrome SVG icon from qrc:/flipx/icons, recoloured to `color`.
// The source artwork is black strokes on transparent; MultiEffect first
// lifts it to white (brightness) and then tints it (colorization), which
// keeps the anti-aliased alpha edges intact.
Item {
    id: root

    property string name
    property color color: Theme.textPrimary
    property real size: Theme.iconSize

    implicitWidth: size
    implicitHeight: size
    Accessible.ignored: true

    Image {
        id: glyph
        anchors.fill: parent
        source: root.name.length > 0 ? Theme.icon(root.name) : ""
        sourceSize: Qt.size(Math.ceil(root.width), Math.ceil(root.height))
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: false
        visible: false
        asynchronous: false
    }

    MultiEffect {
        anchors.fill: glyph
        source: glyph
        visible: glyph.status === Image.Ready
        brightness: 1.0
        colorization: 1.0
        colorizationColor: root.color
    }
}
