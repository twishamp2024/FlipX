import QtQuick
import QtQuick.Layouts

// Full-width notice strip (database problems, graphics fallback ...).
// kind: "warning" | "error" | "info". Dismissable; `shown` drives a soft
// height/opacity transition.
Item {
    id: banner

    property bool shown: false
    property string kind: "warning"
    property string iconName: kind === "info" ? "info" : "warning"
    property string title
    property string message

    signal dismissed()

    readonly property color tone: kind === "error" ? Theme.danger : kind === "info" ? Theme.accentInk : Theme.warning

    implicitHeight: shown ? content.implicitHeight + 2 * Theme.spacingS : 0
    clip: true
    opacity: shown ? 1 : 0
    visible: implicitHeight > 0.5
    Behavior on implicitHeight { NumberAnimation { duration: Theme.durationSlow; easing.type: Easing.OutCubic } }
    Behavior on opacity { NumberAnimation { duration: Theme.durationNormal } }

    Accessible.role: Accessible.AlertMessage
    Accessible.name: title + ". " + message

    Rectangle {
        anchors.fill: parent
        color: Theme.mix(Theme.surface, banner.tone, Theme.dark ? 0.16 : 0.10)
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: Theme.alpha(banner.tone, 0.35)
        }
    }

    RowLayout {
        id: content
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: Theme.spacingL
        anchors.rightMargin: Theme.spacingS
        spacing: Theme.spacingM

        Icon {
            name: banner.iconName
            size: 18
            color: banner.tone
            Layout.alignment: Qt.AlignVCenter
        }
        Text {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            textFormat: Text.StyledText
            text: "<b>" + banner.escapeHtml(banner.title) + "</b>"
                  + (banner.message.length > 0 ? "&nbsp;&nbsp;" + banner.escapeHtml(banner.message) : "")
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontM
            color: Theme.textPrimary
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }
        IconButton {
            iconName: "close"
            iconSize: 14
            buttonSize: 28
            toolTip: qsTr("Dismiss")
            Layout.alignment: Qt.AlignVCenter
            onClicked: banner.dismissed()
        }
    }

    function escapeHtml(s) {
        return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }
}
