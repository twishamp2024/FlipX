import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Effects
import QtQuick.Layouts

// Modal dialog card: serif title, message, optional custom body (default
// property) and a right-aligned button row (`buttons`). Escape and a click
// on the dimmed backdrop close it (rejected()).
Popup {
    id: dialog

    property string title
    property string message
    property string iconName
    property color iconColor: Theme.accentInk
    property int preferredWidth: 460
    default property alias body: bodyColumn.data
    property alias buttons: buttonRow.data

    signal rejected()

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(preferredWidth, (parent ? parent.width : preferredWidth) - 48)
    modal: true
    focus: true
    padding: Theme.spacingXL
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property bool _accepted: false
    function accept() {
        _accepted = true
        close()
    }

    onAboutToShow: _accepted = false
    onOpened: UiState.popupOpened()
    onClosed: {
        UiState.popupClosed()
        if (!_accepted)
            rejected()
    }

    Overlay.modal: Rectangle {
        color: Theme.alpha(Theme.scrim, Theme.scrimOpacity)
        Behavior on opacity { NumberAnimation { duration: Theme.durationNormal } }
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durationNormal; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Theme.durationSlow; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.durationFast }
            NumberAnimation { property: "scale"; from: 1; to: 0.98; duration: Theme.durationFast }
        }
    }

    background: Item {
        Rectangle {
            id: card
            anchors.fill: parent
            radius: Theme.radiusL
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
            shadowOpacity: Theme.shadowOpacity * 1.4
            shadowBlur: 1.0
            shadowVerticalOffset: 12
            autoPaddingEnabled: true
        }
    }

    contentItem: ColumnLayout {
        spacing: Theme.spacingL
        // Popup is not an Item; the accessible dialog node lives here.
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        Accessible.description: dialog.message

        RowLayout {
            spacing: Theme.spacingM
            Layout.fillWidth: true

            Rectangle {
                visible: dialog.iconName.length > 0
                implicitWidth: 36
                implicitHeight: 36
                radius: 18
                color: Theme.alpha(dialog.iconColor, 0.14)
                Layout.alignment: Qt.AlignTop
                Icon {
                    anchors.centerIn: parent
                    name: dialog.iconName
                    size: 18
                    color: dialog.iconColor
                }
            }

            Text {
                text: dialog.title
                visible: text.length > 0
                font.family: Theme.serifFamily
                font.pixelSize: Theme.fontXL
                font.weight: Font.DemiBold
                color: Theme.textPrimary
                wrapMode: Text.Wrap
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
        }

        Text {
            text: dialog.message
            visible: text.length > 0
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontBase
            lineHeight: 1.25
            color: Theme.textSecondary
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            Layout.fillWidth: true
        }

        ColumnLayout {
            id: bodyColumn
            spacing: Theme.spacingM
            visible: children.length > 0
            Layout.fillWidth: true
        }

        RowLayout {
            id: buttonRow
            spacing: Theme.spacingS
            Layout.alignment: Qt.AlignRight
            Layout.topMargin: Theme.spacingS
        }
    }
}
