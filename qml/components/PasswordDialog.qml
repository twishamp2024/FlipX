import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import FlipX.Backend

// Asks for the password of an encrypted PDF (Reader.passwordRequested).
// The field is cleared after every submit/cancel so the password never
// lingers in the UI.
FlxDialog {
    id: dialog

    property bool previousAttemptWrong: false
    property bool submitted: false

    title: qsTr("This book is locked")
    message: qsTr("“%1” is protected with a password. Enter it to open the book.")
             .arg(Reader.title.length > 0 ? Reader.title : qsTr("This PDF"))
    iconName: "info"
    closePolicy: Popup.CloseOnEscape

    function ask(wrong) {
        previousAttemptWrong = wrong
        submitted = false
        passwordField.text = ""
        open()
    }

    function submit() {
        if (passwordField.text.length === 0)
            return
        const pw = passwordField.text
        passwordField.text = ""
        submitted = true
        accept()
        Reader.submitPassword(pw)
    }

    onOpened: passwordField.forceActiveFocus()
    onRejected: {
        passwordField.text = ""
        if (!submitted)
            Reader.cancelPassword()
    }

    FlxTextField {
        id: passwordField
        Layout.fillWidth: true
        echoMode: TextInput.Password
        passwordCharacter: "•"
        placeholderText: qsTr("Password")
        accessibleName: qsTr("Document password")
        invalid: dialog.previousAttemptWrong
        inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhHiddenText
        onAccepted: dialog.submit()
        onTextEdited: dialog.previousAttemptWrong = false
    }

    Text {
        visible: dialog.previousAttemptWrong
        text: qsTr("That password didn't work. Please try again.")
        Layout.fillWidth: true
        font.family: Theme.uiFamily
        font.pixelSize: Theme.fontM
        color: Theme.danger
        wrapMode: Text.Wrap
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }

    buttons: [
        FlxButton {
            text: qsTr("Cancel")
            variant: "ghost"
            onClicked: dialog.close()
        },
        FlxButton {
            text: qsTr("Open book")
            variant: "primary"
            enabled: passwordField.text.length > 0
            onClicked: dialog.submit()
        }
    ]
}
