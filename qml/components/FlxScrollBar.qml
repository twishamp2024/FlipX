import QtQuick
import QtQuick.Controls.Basic

// Slim overlay scroll bar: a thin pill that widens on hover and fades out
// when the view is idle.
ScrollBar {
    id: control

    property color handleColor: Theme.textMuted

    readonly property bool needed: size < 1.0 && size > 0

    padding: 2
    minimumSize: 0.06
    hoverEnabled: true
    policy: needed ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff

    contentItem: Rectangle {
        implicitWidth: control.hovered || control.pressed ? 8 : 5
        implicitHeight: control.hovered || control.pressed ? 8 : 5
        radius: Math.min(width, height) / 2
        color: control.pressed ? Theme.textSecondary : control.handleColor
        opacity: control.active || control.hovered ? (control.pressed ? 0.75 : 0.5) : 0.0
        Behavior on opacity { NumberAnimation { duration: Theme.durationSlow } }
        Behavior on implicitWidth { NumberAnimation { duration: Theme.durationFast } }
        Behavior on implicitHeight { NumberAnimation { duration: Theme.durationFast } }
    }

    background: Item {}
}
