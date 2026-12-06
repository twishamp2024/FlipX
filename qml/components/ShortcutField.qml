import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import FlipX.Backend

// Key-capture field for one shortcut action. Click (or Space/Enter when
// focused) starts capturing; the next key combination is shown, Enter
// accepts it, Escape cancels. A combination already used by another action
// is flagged before (and after) it is accepted.
FocusScope {
    id: root

    property string action
    property bool capturing: false
    property string pending: ""

    readonly property string current: UiState.shortcutFor(action)
    readonly property string shown: capturing ? pending : current
    readonly property string conflict: conflictFor(shown, UiState.shortcutRevision)

    implicitWidth: 300
    implicitHeight: column.implicitHeight

    function conflictFor(sequence, revision) {
        if (!sequence || sequence.length === 0 || revision < 0)
            return ""
        const actions = Settings.shortcutActions()
        const names = []
        for (let i = 0; i < actions.length; ++i) {
            if (actions[i] !== action && UiState.shortcutFor(actions[i]).toLowerCase() === sequence.toLowerCase())
                names.push(UiState.actionLabel(actions[i]))
        }
        return names.join(", ")
    }

    readonly property var keyNames: ({
        [Qt.Key_Left]: "Left", [Qt.Key_Right]: "Right", [Qt.Key_Up]: "Up", [Qt.Key_Down]: "Down",
        [Qt.Key_Home]: "Home", [Qt.Key_End]: "End", [Qt.Key_PageUp]: "PgUp", [Qt.Key_PageDown]: "PgDown",
        [Qt.Key_Space]: "Space", [Qt.Key_Backspace]: "Backspace", [Qt.Key_Delete]: "Del",
        [Qt.Key_Insert]: "Ins", [Qt.Key_Tab]: "Tab", [Qt.Key_Escape]: "Esc",
        [Qt.Key_Return]: "Return", [Qt.Key_Enter]: "Enter", [Qt.Key_Plus]: "+", [Qt.Key_Minus]: "-",
        [Qt.Key_Equal]: "=", [Qt.Key_Comma]: ",", [Qt.Key_Period]: ".", [Qt.Key_Slash]: "/",
        [Qt.Key_Backslash]: "\\", [Qt.Key_Semicolon]: ";", [Qt.Key_Apostrophe]: "'",
        [Qt.Key_BracketLeft]: "[", [Qt.Key_BracketRight]: "]", [Qt.Key_QuoteLeft]: "`"
    })

    function keyName(key) {
        if (keyNames[key] !== undefined)
            return keyNames[key]
        if (key >= Qt.Key_F1 && key <= Qt.Key_F24)
            return "F" + (key - Qt.Key_F1 + 1)
        if ((key >= Qt.Key_A && key <= Qt.Key_Z) || (key >= Qt.Key_0 && key <= Qt.Key_9))
            return String.fromCharCode(key)
        if (key > 0x20 && key < 0x7f)
            return String.fromCharCode(key)
        return ""
    }

    function sequenceFor(event) {
        const k = event.key
        if (k === Qt.Key_Control || k === Qt.Key_Shift || k === Qt.Key_Alt || k === Qt.Key_Meta
                || k === Qt.Key_AltGr || k === Qt.Key_unknown)
            return ""
        const name = keyName(k)
        if (name.length === 0)
            return ""
        let seq = ""
        if (event.modifiers & Qt.ControlModifier) seq += "Ctrl+"
        if (event.modifiers & Qt.AltModifier) seq += "Alt+"
        if (event.modifiers & Qt.MetaModifier) seq += "Meta+"
        // Shift is implied by punctuation such as "+", keep it for letters/keys.
        if ((event.modifiers & Qt.ShiftModifier) && !(k > 0x20 && k < 0x7f && !(k >= Qt.Key_A && k <= Qt.Key_Z)))
            seq += "Shift+"
        return seq + name
    }

    function start() {
        pending = ""
        capturing = true
        captureArea.forceActiveFocus()
    }
    function cancel() {
        capturing = false
        pending = ""
    }
    function accept() {
        if (pending.length > 0)
            Settings.setShortcut(action, pending)
        capturing = false
        pending = ""
    }

    ColumnLayout {
        id: column
        width: parent.width
        spacing: 4

        RowLayout {
            spacing: Theme.spacingS
            Layout.fillWidth: true

            AbstractButton {
                id: captureArea
                Layout.preferredWidth: 170
                implicitHeight: Theme.controlHeight
                hoverEnabled: true
                focusPolicy: Qt.StrongFocus

                Accessible.role: Accessible.Button
                Accessible.name: root.capturing
                                 ? qsTr("Press the new shortcut for %1, Enter to accept, Escape to cancel").arg(UiState.actionLabel(root.action))
                                 : qsTr("Shortcut for %1: %2. Press to change").arg(UiState.actionLabel(root.action)).arg(root.current)

                onClicked: root.capturing ? root.accept() : root.start()
                onActiveFocusChanged: if (!activeFocus && root.capturing) root.cancel()

                Keys.onPressed: (event) => {
                    if (!root.capturing) {
                        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                            root.start()
                            event.accepted = true
                        }
                        return
                    }
                    event.accepted = true
                    if (event.modifiers === Qt.NoModifier) {
                        if (event.key === Qt.Key_Escape) {
                            root.cancel()
                            return
                        }
                        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && root.pending.length > 0) {
                            root.accept()
                            return
                        }
                    }
                    const seq = root.sequenceFor(event)
                    if (seq.length > 0)
                        root.pending = seq
                }
                // While capturing, keep application shortcuts from firing.
                Keys.onShortcutOverride: (event) => event.accepted = root.capturing

                contentItem: Text {
                    text: root.capturing ? (root.pending.length > 0 ? root.pending : qsTr("Press keys…"))
                                         : (root.current.length > 0 ? root.current : qsTr("None"))
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.family: root.capturing && root.pending.length === 0 ? Theme.uiFamily : Theme.monoFamily
                    font.pixelSize: Theme.fontM
                    font.italic: root.capturing && root.pending.length === 0
                    color: root.capturing ? Theme.accentInk : Theme.textPrimary
                    elide: Text.ElideRight
                }
                background: Rectangle {
                    radius: Theme.radiusS + 2
                    color: root.capturing ? Theme.accentSoft : captureArea.hovered ? Theme.surfaceRaised : Theme.surfaceSunken
                    border.width: root.capturing ? 1.5 : 1
                    border.color: root.conflict.length > 0 ? Theme.warning
                                : root.capturing ? Theme.accentInk : Theme.border
                    FocusRing {
                        shown: captureArea.visualFocus && !root.capturing
                        parentRadius: parent.radius
                    }
                }
            }

            FlxButton {
                visible: root.capturing
                text: qsTr("Save")
                compact: true
                variant: "primary"
                enabled: root.pending.length > 0
                focusPolicy: Qt.NoFocus
                onClicked: root.accept()
            }
            IconButton {
                visible: !root.capturing && root.current !== Settings.defaultShortcut(root.action)
                iconName: "rotate"
                iconSize: 15
                buttonSize: 30
                toolTip: qsTr("Reset to %1").arg(Settings.defaultShortcut(root.action))
                onClicked: Settings.setShortcut(root.action, Settings.defaultShortcut(root.action))
            }
        }

        Text {
            visible: root.conflict.length > 0
            Layout.fillWidth: true
            text: qsTr("Also used by: %1").arg(root.conflict)
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontS
            color: Theme.warning
            wrapMode: Text.Wrap
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }
}
