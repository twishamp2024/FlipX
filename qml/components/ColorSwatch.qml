import QtQuick
import QtQuick.Controls.Basic

// Round colour choice. `iconName` draws a glyph instead of a fill (e.g. "plus"
// for a custom colour picker); `split` shows the theme default as half/half.
AbstractButton {
    id: swatch

    property color swatchColor: "transparent"
    property color secondColor: "transparent"
    property bool split: false
    property bool selected: false
    property string label
    property string iconName
    property real diameter: 32

    implicitWidth: diameter + 8
    implicitHeight: diameter + 8
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: iconName.length > 0 ? Accessible.Button : Accessible.RadioButton
    Accessible.name: label
    Accessible.checkable: iconName.length === 0
    Accessible.checked: selected

    contentItem: Item {
        Rectangle {
            id: ring
            anchors.centerIn: parent
            width: swatch.diameter + 8
            height: width
            radius: width / 2
            color: "transparent"
            border.width: 2
            border.color: swatch.selected ? Theme.accentInk : (swatch.hovered ? Theme.borderStrong : "transparent")
            Behavior on border.color { ColorAnimation { duration: Theme.durationFast } }
        }
        Rectangle {
            id: dot
            anchors.centerIn: parent
            width: swatch.diameter
            height: width
            radius: width / 2
            color: swatch.iconName.length > 0 ? Theme.surfaceSunken : swatch.swatchColor
            border.width: 1
            border.color: Theme.alpha(Theme.textPrimary, 0.15)
            scale: swatch.down ? 0.92 : 1
            Behavior on scale { NumberAnimation { duration: Theme.durationFast } }
            // Right half in the second colour: a rectangular clip of a full
            // disc (a Rectangle's clip ignores its radius).
            Item {
                visible: swatch.split
                x: parent.width / 2
                width: parent.width / 2
                height: parent.height
                clip: true
                Rectangle {
                    x: -parent.x
                    width: dot.width
                    height: dot.height
                    radius: width / 2
                    color: swatch.secondColor
                    border.width: 1
                    border.color: Theme.alpha(Theme.textPrimary, 0.15)
                }
            }
            Icon {
                visible: swatch.iconName.length > 0
                anchors.centerIn: parent
                name: swatch.iconName
                size: 16
                color: Theme.textSecondary
            }
            Icon {
                visible: swatch.selected && swatch.iconName.length === 0
                anchors.centerIn: parent
                name: "check"
                size: 15
                color: Theme.luminance(swatch.swatchColor) > 0.45 ? "#1F1B16" : "#FFFFFF"
            }
        }
        FocusRing {
            anchors.fill: ring
            shown: swatch.visualFocus
            parentRadius: ring.radius
        }
    }

    background: Item {}

    FlxToolTip {
        visible: swatch.hovered && swatch.label.length > 0
        text: swatch.label
    }
}
