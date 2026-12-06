import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Text button. variant: "primary" (accent fill), "secondary" (outlined
// surface), "ghost" (text only) or "danger" (destructive fill).
Button {
    id: control

    property string variant: "secondary"
    property string iconName
    property string toolTip
    property bool compact: false

    readonly property bool isPrimary: variant === "primary"
    readonly property bool isDanger: variant === "danger"
    readonly property bool isGhost: variant === "ghost"

    readonly property color fillColor: isPrimary ? (down ? Theme.accentPressed : hovered ? Theme.accentHover : Theme.accent)
                                     : isDanger ? (down ? Qt.darker(Theme.danger, 1.15) : hovered ? Qt.darker(Theme.danger, 1.07) : Theme.danger)
                                     : isGhost ? (down ? Theme.pressOverlay : hovered ? Theme.hoverOverlay : "transparent")
                                     : (down ? Theme.surfaceSunken : hovered ? Theme.mix(Theme.surfaceRaised, Theme.surfaceSunken, 0.5) : Theme.surfaceRaised)
    readonly property color labelColor: isPrimary ? Theme.accentText
                                      : isDanger ? "#FFFFFF"
                                      : isGhost ? Theme.accentInk
                                      : Theme.textPrimary

    implicitHeight: compact ? Theme.controlHeight - 4 : Theme.controlHeight
    implicitWidth: Math.max(implicitHeight, implicitContentWidth + leftPadding + rightPadding)
    leftPadding: iconName.length > 0 ? Theme.spacingM : Theme.spacingL
    rightPadding: Theme.spacingL
    topPadding: 0
    bottomPadding: 0
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    font.family: Theme.uiFamily
    font.pixelSize: compact ? Theme.fontM : Theme.fontBase
    font.weight: Font.DemiBold
    opacity: enabled ? 1 : 0.45

    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.description: toolTip

    contentItem: RowLayout {
        spacing: Theme.spacingS
        Icon {
            visible: control.iconName.length > 0
            name: control.iconName
            size: 16
            color: control.labelColor
            Layout.alignment: Qt.AlignVCenter
        }
        Text {
            text: control.text
            font: control.font
            color: control.labelColor
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
        }
    }

    background: Rectangle {
        radius: Theme.radiusS + 2
        color: control.fillColor
        border.width: control.variant === "secondary" ? 1 : 0
        border.color: control.hovered ? Theme.borderStrong : Theme.border
        Behavior on color { ColorAnimation { duration: Theme.durationFast } }

        FocusRing {
            shown: control.visualFocus
            parentRadius: parent.radius
        }
    }

    FlxToolTip {
        visible: control.hovered && control.toolTip.length > 0
        text: control.toolTip
    }
}
