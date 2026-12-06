import QtQuick
import QtQuick.Layouts

// One preference: title + description on the left, the control (default
// property) on the right. `stacked` puts the control below the text for
// wide controls (swatches, theme cards, sliders with labels).
Item {
    id: row

    property string title
    property string description
    property string note                 // e.g. "Applies after restart"
    property bool first: false
    property bool stacked: false
    default property alias control: controlSlot.data

    Layout.fillWidth: true
    implicitHeight: layout.implicitHeight + 2 * Theme.spacingL

    Accessible.role: Accessible.Grouping
    Accessible.name: title
    Accessible.description: description

    Rectangle {
        visible: !row.first
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: Theme.spacingL
        anchors.rightMargin: Theme.spacingL
        height: 1
        color: Theme.border
    }

    GridLayout {
        id: layout
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: Theme.spacingL
        anchors.rightMargin: Theme.spacingL
        columns: row.stacked ? 1 : 2
        columnSpacing: Theme.spacingXL
        rowSpacing: Theme.spacingM

        ColumnLayout {
            spacing: 3
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter

            Text {
                text: row.title
                Layout.fillWidth: true
                font.family: Theme.uiFamily
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
                color: Theme.textPrimary
                wrapMode: Text.Wrap
            }
            Text {
                visible: row.description.length > 0
                text: row.description
                Layout.fillWidth: true
                font.family: Theme.uiFamily
                font.pixelSize: Theme.fontM
                lineHeight: 1.2
                color: Theme.textSecondary
                wrapMode: Text.Wrap
            }
            RowLayout {
                visible: row.note.length > 0
                spacing: 5
                Layout.topMargin: 2
                Icon {
                    name: "info"
                    size: 13
                    color: Theme.warning
                }
                Text {
                    text: row.note
                    Layout.fillWidth: true
                    font.family: Theme.uiFamily
                    font.pixelSize: Theme.fontS
                    color: Theme.warning
                    wrapMode: Text.Wrap
                }
            }
        }

        RowLayout {
            id: controlSlot
            spacing: Theme.spacingS
            Layout.alignment: row.stacked ? Qt.AlignLeft : (Qt.AlignRight | Qt.AlignVCenter)
        }
    }
}
