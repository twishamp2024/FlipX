import QtQuick

// Single-button informational / error dialog.
FlxDialog {
    id: dialog

    property string okText: qsTr("OK")

    buttons: [
        FlxButton {
            id: okButton
            text: dialog.okText
            variant: "primary"
            onClicked: dialog.accept()
        }
    ]

    onOpened: okButton.forceActiveFocus()
}
