import QtQuick

// Keyboard focus indicator drawn just outside its parent's bounds.
// Set `shown` to the control's visualFocus (keyboard-initiated focus).
Rectangle {
    id: ring

    property bool shown: false
    property real radiusOffset: 3
    property real parentRadius: Theme.radiusS

    anchors.fill: parent
    anchors.margins: -3
    radius: parentRadius + radiusOffset
    color: "transparent"
    border.width: 2
    border.color: Theme.focusRing
    opacity: shown ? 1 : 0
    visible: opacity > 0
    z: 100
    Accessible.ignored: true

    Behavior on opacity { NumberAnimation { duration: Theme.durationFast } }
}
