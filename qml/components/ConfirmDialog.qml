import QtQuick

// Two-button confirmation. `destructive` paints the confirm button red.
FlxDialog {
    id: dialog

    property string confirmText: qsTr("OK")
    property string cancelText: qsTr("Cancel")
    property bool destructive: false

    signal confirmed()

    buttons: [
        FlxButton {
            text: dialog.cancelText
            variant: "ghost"
            onClicked: dialog.close()
        },
        FlxButton {
            id: confirmButton
            text: dialog.confirmText
            variant: dialog.destructive ? "danger" : "primary"
            onClicked: {
                dialog.accept()
                dialog.confirmed()
            }
        }
    ]

    onOpened: confirmButton.forceActiveFocus()
}
