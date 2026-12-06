import QtQuick
import QtQuick.Controls.Basic

// Single-line text input with themed frame and focus highlight.
TextField {
    id: control

    property string accessibleName
    property bool invalid: false

    implicitHeight: Theme.controlHeight
    implicitWidth: 200
    leftPadding: Theme.spacingM
    rightPadding: Theme.spacingM
    topPadding: 0
    bottomPadding: 0
    verticalAlignment: TextInput.AlignVCenter
    font.family: Theme.uiFamily
    font.pixelSize: Theme.fontBase
    color: Theme.textPrimary
    placeholderTextColor: Theme.textMuted
    selectionColor: Theme.alpha(Theme.accent, 0.35)
    selectedTextColor: Theme.textPrimary
    selectByMouse: true
    hoverEnabled: true

    Accessible.role: Accessible.EditableText
    Accessible.name: accessibleName.length > 0 ? accessibleName : placeholderText

    background: Rectangle {
        radius: Theme.radiusS + 2
        color: control.activeFocus ? Theme.surfaceRaised : Theme.surfaceSunken
        border.width: control.activeFocus || control.invalid ? 1.5 : 1
        border.color: control.invalid ? Theme.danger
                    : control.activeFocus ? Theme.accentInk
                    : control.hovered ? Theme.borderStrong : Theme.border
        Behavior on color { ColorAnimation { duration: Theme.durationFast } }
        Behavior on border.color { ColorAnimation { duration: Theme.durationFast } }
    }
}
