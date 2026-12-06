import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import FlipX.Backend

// Bottom reading bar: first / previous, the page field ("12 / 340"), the
// scrubbing slider with page preview, next / last.
FocusScope {
    id: bar

    // Draws a surface behind the controls (used when floating over pages).
    property bool floating: false

    implicitHeight: Theme.toolbarHeight

    Rectangle {
        anchors.fill: parent
        color: bar.floating ? Theme.alpha(Theme.surface, 0.97) : Theme.surface
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: 1
            color: Theme.border
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.spacingL
        anchors.rightMargin: Theme.spacingL
        spacing: Theme.spacingXS

        IconButton {
            iconName: "first-page"
            toolTip: qsTr("First page")
            shortcutAction: "firstPage"
            enabled: Reader.canGoPrevious
            onClicked: Reader.first()
        }
        IconButton {
            iconName: "chevron-left"
            toolTip: qsTr("Previous page")
            shortcutAction: "previousPage"
            enabled: Reader.canGoPrevious
            onClicked: Reader.previous()
        }

        PageNumberField {
            Layout.leftMargin: Theme.spacingS
            Layout.rightMargin: Theme.spacingM
            Layout.alignment: Qt.AlignVCenter
        }

        PageScrubber {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
        }

        Text {
            Layout.leftMargin: Theme.spacingM
            Layout.rightMargin: Theme.spacingS
            Layout.alignment: Qt.AlignVCenter
            text: UiState.percentText(Reader.progress)
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontS
            font.features: { "tnum": 1 }
            color: Theme.textMuted
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("%1 read").arg(text)
        }

        IconButton {
            iconName: "chevron-right"
            toolTip: qsTr("Next page")
            shortcutAction: "nextPage"
            enabled: Reader.canGoNext
            onClicked: Reader.next()
        }
        IconButton {
            iconName: "last-page"
            toolTip: qsTr("Last page")
            shortcutAction: "lastPage"
            enabled: Reader.canGoNext
            onClicked: Reader.last()
        }
    }
}
