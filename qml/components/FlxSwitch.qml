import QtQuick
import QtQuick.Controls.Basic

// Toggle switch. Like SegmentedControl it emits `toggled` and leaves the
// owner to write the backend value; `checked` should be bound to it.
Switch {
    id: control

    property string accessibleName

    implicitWidth: 42
    implicitHeight: 24
    padding: 0
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.CheckBox
    Accessible.name: accessibleName.length > 0 ? accessibleName : text
    Accessible.checkable: true
    Accessible.checked: checked

    indicator: Rectangle {
        implicitWidth: 42
        implicitHeight: 24
        x: control.leftPadding
        anchors.verticalCenter: parent.verticalCenter
        radius: height / 2
        color: control.checked ? Theme.accent : Theme.surfaceSunken
        border.width: control.checked ? 0 : 1
        border.color: control.hovered ? Theme.borderStrong : Theme.border
        opacity: control.enabled ? 1 : 0.45
        Behavior on color { ColorAnimation { duration: Theme.durationNormal } }

        Rectangle {
            width: 18
            height: 18
            radius: 9
            y: 3
            x: control.checked ? parent.width - width - 3 : 3
            color: control.checked ? Theme.accentText : (Theme.dark ? "#CFC6B7" : "#FFFFFF")
            border.width: control.checked ? 0 : 1
            border.color: Theme.borderStrong
            Behavior on x { NumberAnimation { duration: Theme.durationNormal; easing.type: Easing.OutCubic } }
        }

        FocusRing {
            shown: control.visualFocus
            parentRadius: parent.radius
        }
    }

    contentItem: Item {}
}
