import QtQuick
import QtQuick.Controls.Basic

// Text field with a leading search glyph and a trailing clear button.
FlxTextField {
    id: control

    signal cleared()

    leftPadding: 34
    rightPadding: text.length > 0 ? 34 : Theme.spacingM

    Keys.onEscapePressed: (event) => {
        if (control.text.length > 0) {
            control.clear()
            control.cleared()
            event.accepted = true
        } else {
            event.accepted = false
        }
    }

    Icon {
        name: "search"
        size: 16
        color: control.activeFocus ? Theme.accentInk : Theme.textMuted
        anchors.left: parent.left
        anchors.leftMargin: 11
        anchors.verticalCenter: parent.verticalCenter
    }

    IconButton {
        visible: control.text.length > 0
        iconName: "close"
        iconSize: 14
        buttonSize: 24
        round: true
        toolTip: qsTr("Clear")
        anchors.right: parent.right
        anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        onClicked: {
            control.clear()
            control.cleared()
            control.forceActiveFocus()
        }
    }
}
