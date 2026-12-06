import QtQuick
import QtQuick.Layouts

// A titled card holding SettingRows. Rows are separated by hairlines
// (each SettingRow draws its own top divider except the first).
ColumnLayout {
    id: group

    property string title
    property string description
    default property alias rows: rowColumn.data

    spacing: Theme.spacingS
    Layout.fillWidth: true

    Text {
        visible: group.title.length > 0
        text: group.title
        Layout.fillWidth: true
        font.family: Theme.uiFamily
        font.pixelSize: Theme.fontS
        font.weight: Font.DemiBold
        font.letterSpacing: 0.8
        font.capitalization: Font.AllUppercase
        color: Theme.textMuted
        Accessible.role: Accessible.Heading
        Accessible.name: group.title
    }
    Text {
        visible: group.description.length > 0
        text: group.description
        Layout.fillWidth: true
        font.family: Theme.uiFamily
        font.pixelSize: Theme.fontM
        color: Theme.textSecondary
        wrapMode: Text.Wrap
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: rowColumn.implicitHeight
        radius: Theme.radiusL
        color: Theme.surfaceRaised
        border.width: 1
        border.color: Theme.border

        ColumnLayout {
            id: rowColumn
            anchors.left: parent.left
            anchors.right: parent.right
            spacing: 0
        }
    }
}
