import QtQuick
import QtQuick.Controls.Basic

// Slim slider with accent fill and a round handle that grows on hover.
Slider {
    id: control

    property string accessibleName
    property color fillColor: Theme.accent
    property real trackHeight: 4

    implicitWidth: 220
    implicitHeight: 24
    padding: 0
    leftPadding: 8
    rightPadding: 8
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.Slider
    Accessible.name: accessibleName

    background: Item {
        x: control.leftPadding
        y: control.topPadding + control.availableHeight / 2 - height / 2
        width: control.availableWidth
        height: control.trackHeight
        implicitWidth: 200
        implicitHeight: control.trackHeight

        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: Theme.surfaceSunken
            border.width: 1
            border.color: Theme.border
        }
        Rectangle {
            width: control.visualPosition * parent.width
            height: parent.height
            radius: height / 2
            color: control.fillColor
            opacity: control.enabled ? 1 : 0.4
        }
    }

    handle: Rectangle {
        readonly property real d: control.pressed ? 18 : control.hovered || control.visualFocus ? 16 : 14
        x: control.leftPadding + control.visualPosition * control.availableWidth - width / 2
        y: control.topPadding + control.availableHeight / 2 - height / 2
        width: d
        height: d
        radius: d / 2
        color: Theme.dark ? "#EFE8DC" : "#FFFFFF"
        border.width: 2
        border.color: control.enabled ? control.fillColor : Theme.borderStrong
        Behavior on width { NumberAnimation { duration: Theme.durationFast } }
        Behavior on height { NumberAnimation { duration: Theme.durationFast } }

        FocusRing {
            shown: control.visualFocus
            parentRadius: parent.radius
        }
    }
}
