import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Menu entry with optional icon, check mark, shortcut hint and danger tint.
MenuItem {
    id: control

    property string iconName
    property string hint
    property bool danger: false
    // Radio-like entries: show a check mark when `selected`, without making
    // the item checkable (which would break a binding on `checked`).
    property bool selectable: false
    property bool selected: false

    readonly property color labelColor: !enabled ? Theme.alpha(Theme.textMuted, 0.6)
                                      : danger ? Theme.danger : Theme.textPrimary

    implicitHeight: visible ? Theme.controlHeight : 0
    implicitWidth: Math.max(180, row.implicitWidth + leftPadding + rightPadding)
    leftPadding: Theme.spacingM
    rightPadding: Theme.spacingM
    topPadding: 0
    bottomPadding: 0
    hoverEnabled: true
    font.family: Theme.uiFamily
    font.pixelSize: Theme.fontBase

    Accessible.role: Accessible.MenuItem
    Accessible.name: text

    indicator: Item {}
    arrow: Item {}

    contentItem: RowLayout {
        id: row
        spacing: Theme.spacingM
        Item {
            implicitWidth: 16
            implicitHeight: 16
            visible: control.iconName.length > 0 || control.checkable || control.selectable
            Icon {
                anchors.fill: parent
                name: control.selectable ? (control.selected ? "check" : "") : control.checkable ? (control.checked ? "check" : "") : control.iconName
                size: 16
                color: control.checkable || control.selectable ? Theme.accentInk : (control.danger ? Theme.danger : Theme.textSecondary)
            }
        }
        Text {
            text: control.text
            font: control.font
            color: control.labelColor
            elide: Text.ElideRight
            Layout.fillWidth: true
            verticalAlignment: Text.AlignVCenter
        }
        Text {
            visible: control.hint.length > 0
            text: control.hint
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontS
            color: Theme.textMuted
            verticalAlignment: Text.AlignVCenter
        }
    }

    background: Rectangle {
        implicitHeight: Theme.controlHeight
        radius: Theme.radiusS
        color: control.down ? Theme.pressOverlay
             : control.highlighted || control.hovered ? (control.danger ? Theme.alpha(Theme.danger, 0.10) : Theme.hoverOverlay)
             : "transparent"
    }
}
