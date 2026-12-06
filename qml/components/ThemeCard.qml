import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Effects

// Theme choice card with a miniature preview of the palette (a toolbar, a
// shelf of covers and an open book). `split` shows light and dark halves
// for the "system" option.
AbstractButton {
    id: card

    property string value
    property string label
    property var scheme: ({})
    property var altPalette: null       // second half when split
    property bool selected: false

    implicitWidth: 148
    implicitHeight: 128
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.RadioButton
    Accessible.name: label
    Accessible.checkable: true
    Accessible.checked: selected

    component Preview: Item {
        id: preview
        property var pal: ({})
        clip: true
        Rectangle {
            anchors.fill: parent
            color: preview.pal.background || "#F4EFE6"
        }
        Rectangle {
            width: parent.width
            height: 12
            color: preview.pal.surface || "#FBF8F1"
            Rectangle {
                x: 6
                y: 4
                width: 18
                height: 4
                radius: 2
                color: Theme.accent
            }
        }
        Row {
            x: 10
            y: 22
            spacing: 6
            Repeater {
                model: 3
                delegate: Rectangle {
                    required property int index
                    width: 20
                    height: 28
                    radius: 2
                    color: Theme.clothColors[(index * 5 + 2) % Theme.clothColors.length]
                }
            }
        }
        Rectangle {
            x: 10
            y: 58
            width: parent.width - 20
            height: 4
            radius: 2
            color: preview.pal.textPrimary || "#1F1B16"
            opacity: 0.5
        }
        Rectangle {
            x: 10
            y: 66
            width: (parent.width - 20) * 0.6
            height: 3
            radius: 1.5
            color: preview.pal.textMuted || "#6F6558"
            opacity: 0.5
        }
    }

    contentItem: Column {
        spacing: Theme.spacingS
        Item {
            width: card.width
            height: card.height - 26

            Rectangle {
                id: frame
                anchors.fill: parent
                radius: Theme.radiusM
                color: "transparent"
                border.width: card.selected ? 2 : 1
                border.color: card.selected ? Theme.accent : (card.hovered ? Theme.borderStrong : Theme.border)
                z: 2
                Behavior on border.color { ColorAnimation { duration: Theme.durationFast } }

                FocusRing {
                    shown: card.visualFocus
                    parentRadius: Theme.radiusM
                }
            }

            Item {
                id: previewArea
                anchors.fill: parent
                anchors.margins: 1
                layer.enabled: true
                layer.effect: MultiEffect {
                    maskEnabled: true
                    maskSource: maskRect
                    maskThresholdMin: 0.5
                    maskSpreadAtMin: 1.0
                }

                Preview {
                    anchors.fill: parent
                    pal: card.scheme
                }
                Preview {
                    visible: card.altPalette !== null
                    x: parent.width / 2
                    width: parent.width / 2
                    height: parent.height
                    pal: card.altPalette !== null ? card.altPalette : ({})
                }
            }
            Rectangle {
                id: maskRect
                anchors.fill: previewArea
                radius: Theme.radiusM - 1
                visible: false
                layer.enabled: true
            }

            Rectangle {
                visible: card.selected
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 6
                width: 20
                height: 20
                radius: 10
                color: Theme.accent
                z: 3
                Icon {
                    anchors.centerIn: parent
                    name: "check"
                    size: 12
                    color: Theme.accentText
                }
            }
        }
        Text {
            width: card.width
            text: card.label
            horizontalAlignment: Text.AlignHCenter
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontM
            font.weight: card.selected ? Font.DemiBold : Font.Normal
            color: card.selected ? Theme.textPrimary : Theme.textSecondary
        }
    }

    background: Item {}
}
