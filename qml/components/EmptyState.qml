import QtQuick
import QtQuick.Layouts

// Centered illustration + headline + hint + optional action button.
Item {
    id: empty

    property string iconName: "logo"
    property string headline
    property string hint
    property string actionText
    property string actionIcon
    property string secondaryText
    property bool busy: false

    signal actionTriggered()
    signal secondaryTriggered()

    implicitHeight: column.implicitHeight
    implicitWidth: column.implicitWidth

    ColumnLayout {
        id: column
        anchors.centerIn: parent
        width: Math.min(440, empty.width - 48)
        spacing: Theme.spacingM

        Item {
            Layout.alignment: Qt.AlignHCenter
            implicitWidth: 112
            implicitHeight: 112
            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: Theme.accentSoft
            }
            Rectangle {
                anchors.fill: parent
                anchors.margins: 14
                radius: width / 2
                color: "transparent"
                border.width: 1
                border.color: Theme.alpha(Theme.accent, 0.25)
            }
            Icon {
                anchors.centerIn: parent
                name: empty.iconName
                size: 46
                color: Theme.accentInk
            }
            LoadingIndicator {
                anchors.fill: parent
                visible: empty.busy
                running: empty.busy
                lineWidth: 2
            }
        }

        Text {
            text: empty.headline
            Layout.fillWidth: true
            Layout.topMargin: Theme.spacingS
            horizontalAlignment: Text.AlignHCenter
            font.family: Theme.serifFamily
            font.pixelSize: Theme.fontDisplay
            color: Theme.textPrimary
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Text {
            visible: empty.hint.length > 0
            text: empty.hint
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontBase
            lineHeight: 1.3
            color: Theme.textSecondary
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: Theme.spacingM
            spacing: Theme.spacingS
            FlxButton {
                visible: empty.secondaryText.length > 0
                text: empty.secondaryText
                variant: "secondary"
                onClicked: empty.secondaryTriggered()
            }
            FlxButton {
                visible: empty.actionText.length > 0
                text: empty.actionText
                iconName: empty.actionIcon
                variant: "primary"
                onClicked: empty.actionTriggered()
            }
        }
    }
}
