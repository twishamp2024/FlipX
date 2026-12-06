import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import FlipX.Backend

// Confirmation before leaving the app for a link found in a PDF. The URL is
// shown in full (monospace, selectable) so the reader can see exactly where
// it goes; nothing is opened unless "Open in browser" is pressed, and only
// http(s)/mailto URLs are accepted (Platform.isSafeExternalUrl).
FlxDialog {
    id: dialog

    property string url
    readonly property bool safe: url.length > 0 && Platform.isSafeExternalUrl(url)
    readonly property string host: {
        const m = /^[a-zA-Z][a-zA-Z0-9+.-]*:\/\/([^\/?#:]+)/.exec(url)
        return m ? m[1] : ""
    }

    title: qsTr("Open external link?")
    message: safe
             ? (host.length > 0
                ? qsTr("This book links to %1. FlipX never opens links on its own — check the address before continuing.").arg(host)
                : qsTr("This book links to the address below. FlipX never opens links on its own — check it before continuing."))
             : qsTr("This link uses a type of address FlipX does not open for your safety. Only web (http, https) and e-mail links can be opened.")
    iconName: safe ? "link" : "warning"
    iconColor: safe ? Theme.accentInk : Theme.warning
    preferredWidth: 520

    function ask(target) {
        url = String(target)
        open()
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: urlText.implicitHeight + 2 * Theme.spacingM
        radius: Theme.radiusS
        color: Theme.surfaceSunken
        border.width: 1
        border.color: Theme.border

        TextEdit {
            id: urlText
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.margins: Theme.spacingM
            text: dialog.url
            readOnly: true
            selectByMouse: true
            wrapMode: TextEdit.WrapAnywhere
            textFormat: TextEdit.PlainText
            font.family: Theme.monoFamily
            font.pixelSize: Theme.fontM
            color: Theme.textPrimary
            selectionColor: Theme.alpha(Theme.accent, 0.35)
            selectedTextColor: Theme.textPrimary
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("Link address: %1").arg(dialog.url)
        }
    }

    buttons: [
        FlxButton {
            text: qsTr("Copy address")
            iconName: "copy"
            variant: "ghost"
            onClicked: {
                Platform.copyToClipboard(dialog.url)
                UiState.toast(qsTr("Link copied"), "success")
            }
        },
        FlxButton {
            text: qsTr("Cancel")
            variant: "secondary"
            onClicked: dialog.close()
        },
        FlxButton {
            id: openButton
            text: qsTr("Open in browser")
            variant: "primary"
            enabled: dialog.safe
            onClicked: {
                const target = dialog.url
                dialog.accept()
                if (!Platform.openExternalUrl(target))
                    UiState.toast(qsTr("The link could not be opened."), "error")
            }
        }
    ]
}
