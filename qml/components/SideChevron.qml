import QtQuick
import QtQuick.Controls.Basic

// Large, quiet previous/next control shown at the side of the book while
// the pointer is near it. `forward` selects the arrow; `revealed` is driven
// by the reader's pointer tracking.
AbstractButton {
    id: control

    property bool forward: true
    property bool revealed: false
    property string toolTip

    implicitWidth: 52
    implicitHeight: 104
    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    opacity: enabled && (revealed || hovered) ? 1 : 0
    visible: opacity > 0.01
    Behavior on opacity { NumberAnimation { duration: Theme.durationNormal } }

    Accessible.role: Accessible.Button
    Accessible.name: toolTip

    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            name: control.forward ? "chevron-right" : "chevron-left"
            size: 26
            color: Theme.readingInk
            opacity: control.hovered ? 0.95 : 0.6
            Behavior on opacity { NumberAnimation { duration: Theme.durationFast } }
        }
    }

    background: Rectangle {
        radius: width / 2
        color: Theme.readingBackgroundDark ? Qt.rgba(1, 1, 1, control.down ? 0.16 : control.hovered ? 0.11 : 0.05)
                                           : Qt.rgba(0, 0, 0, control.down ? 0.12 : control.hovered ? 0.08 : 0.035)
        Behavior on color { ColorAnimation { duration: Theme.durationFast } }
    }

    FlxToolTip {
        visible: control.hovered && control.toolTip.length > 0
        text: control.toolTip
    }
}
