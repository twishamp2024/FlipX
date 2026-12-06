import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Effects

// Popup menu: raised card with soft shadow. Use FlxMenuItem /
// FlxMenuSeparator inside.
Menu {
    id: menu

    padding: 6
    margins: 8
    font.family: Theme.uiFamily
    font.pixelSize: Theme.fontBase

    onOpened: UiState.popupOpened()
    onClosed: UiState.popupClosed()

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durationFast }
            NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Theme.durationFast; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 120 }
    }

    background: Item {
        implicitWidth: 200
        Rectangle {
            id: card
            anchors.fill: parent
            radius: Theme.radiusM
            color: Theme.surfaceRaised
            border.width: 1
            border.color: Theme.border
            visible: false
        }
        MultiEffect {
            anchors.fill: card
            source: card
            shadowEnabled: true
            shadowColor: Theme.shadow
            shadowOpacity: Theme.shadowOpacity * 1.2
            shadowBlur: 0.7
            shadowVerticalOffset: 6
            autoPaddingEnabled: true
        }
    }
}
