import QtQuick
import QtQuick.Controls.Basic

// Square icon-only button with hover/pressed/checked states, a tooltip that
// includes the keyboard shortcut (when `shortcutAction` names an AppSettings
// action) and a keyboard focus ring.
Button {
    id: control

    property string iconName
    property string toolTip
    property string shortcutAction
    property color iconColor: Theme.textSecondary
    property color checkedIconColor: Theme.accentInk
    property real iconSize: Theme.iconSize
    property real buttonSize: Theme.iconButtonSize
    property bool round: false
    // Draws a subtle surface even at rest (for buttons floating over pages).
    property bool filled: false
    // Toggle-style button: bind `checked` to the state and handle onClicked;
    // `checkable` is left false so a click never breaks that binding.
    property bool toggle: false
    property color fillColor: Theme.surfaceRaised

    readonly property string shortcutText: shortcutAction.length > 0 ? UiState.shortcutFor(shortcutAction) : ""

    implicitWidth: buttonSize
    implicitHeight: buttonSize
    padding: 0
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    display: AbstractButton.IconOnly

    Accessible.role: toggle || checkable ? Accessible.CheckBox : Accessible.Button
    Accessible.name: toolTip
    Accessible.description: shortcutText.length > 0 ? qsTr("Shortcut: %1").arg(shortcutText) : ""
    Accessible.checkable: toggle || checkable
    Accessible.checked: checked

    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            name: control.iconName
            size: control.iconSize
            color: !control.enabled ? Theme.alpha(Theme.textMuted, 0.5)
                 : control.checked ? control.checkedIconColor
                 : control.hovered ? Theme.textPrimary : control.iconColor
            Behavior on color { ColorAnimation { duration: Theme.durationFast } }
        }
    }

    background: Rectangle {
        radius: control.round ? width / 2 : Theme.radiusS
        color: control.checked ? Theme.accentSoft
             : control.down ? Theme.pressOverlay
             : control.hovered ? Theme.hoverOverlay
             : control.filled ? control.fillColor : "transparent"
        border.width: control.filled ? 1 : 0
        border.color: Theme.border
        Behavior on color { ColorAnimation { duration: Theme.durationFast } }

        FocusRing {
            shown: control.visualFocus
            parentRadius: parent.radius
        }
    }

    FlxToolTip {
        visible: control.hovered && control.toolTip.length > 0
        text: UiState.withShortcut(control.toolTip, control.shortcutText)
    }
}
