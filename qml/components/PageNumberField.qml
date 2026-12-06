import QtQuick
import QtQuick.Controls.Basic
import FlipX.Backend

// "12 / 340" page indicator that doubles as a "go to page" field: click (or
// Tab into) the number, type a page and press Enter; Escape restores it.
FocusScope {
    id: root

    readonly property int pageCount: Reader.pageCount
    readonly property string displayText: {
        if (!Reader.documentOpen || pageCount <= 0)
            return "–"
        const a = Reader.firstVisiblePage
        const b = Reader.secondVisiblePage
        if (a >= 0 && b >= 0)
            return (a + 1) + "–" + (b + 1)
        return String(Math.max(a, b, Reader.currentPage) + 1)
    }

    // The field text is assigned imperatively while editing (which removes
    // any binding), so keep it in sync explicitly whenever it is not being
    // edited.
    onDisplayTextChanged: {
        if (!field.activeFocus)
            field.text = displayText
    }

    implicitWidth: row.implicitWidth
    implicitHeight: Theme.controlHeight - 4

    function commit() {
        const n = parseInt(field.text, 10)
        if (!isNaN(n) && n >= 1 && n <= pageCount)
            Reader.goToPage(n - 1, true)
        else
            UiState.toast(qsTr("Enter a page between 1 and %1").arg(pageCount), "warning")
        field.text = displayText
        field.focus = false
    }

    Row {
        id: row
        spacing: 6
        anchors.verticalCenter: parent.verticalCenter

        FlxTextField {
            id: field
            width: Math.max(52, Math.min(96, contentWidth + leftPadding + rightPadding + 4))
            height: root.implicitHeight
            leftPadding: 8
            rightPadding: 8
            horizontalAlignment: TextInput.AlignHCenter
            font.pixelSize: Theme.fontM
            font.features: { "tnum": 1 }
            text: root.displayText
            accessibleName: qsTr("Current page, type a page number and press Enter")
            validator: IntValidator { bottom: 1; top: Math.max(1, root.pageCount) }
            inputMethodHints: Qt.ImhDigitsOnly
            enabled: Reader.documentOpen && root.pageCount > 0

            onActiveFocusChanged: {
                if (activeFocus) {
                    text = String(Math.max(0, Reader.currentPage) + 1)
                    selectAll()
                } else {
                    text = root.displayText
                }
            }
            onAccepted: root.commit()
            Keys.onEscapePressed: (event) => {
                text = root.displayText
                focus = false
                event.accepted = true
            }
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: "/ " + (root.pageCount > 0 ? root.pageCount : "–")
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontM
            font.features: { "tnum": 1 }
            color: Theme.textSecondary
            Accessible.ignored: true
        }
    }

    Connections {
        target: Reader
        function onCurrentPageChanged() {
            if (!field.activeFocus)
                field.text = root.displayText
        }
        function onDocumentChanged() {
            if (!field.activeFocus)
                field.text = root.displayText
        }
    }
}
