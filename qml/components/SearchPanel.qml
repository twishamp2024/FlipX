pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import FlipX.Backend

// Right-hand search panel: query field (Enter searches, Enter again goes to
// the next hit), match-case / whole-word toggles, progress, result count,
// previous / next and the result list with the match emphasised.
FloatingPanel {
    id: panel

    signal closeRequested()

    property bool matchCase: false
    property bool wholeWord: false

    edge: "right"

    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Search in book")

    function focusField() {
        field.forceActiveFocus()
        field.selectAll()
    }

    function runSearch() {
        const q = field.text.trim()
        if (q.length === 0) {
            Reader.clearSearch()
            return
        }
        if (q === Reader.searchQuery && Reader.searchResults.count > 0 && !Reader.searching)
            Reader.nextResult()
        else
            Reader.search(q, panel.matchCase, panel.wholeWord)
    }

    function rerun() {
        const q = field.text.trim()
        if (q.length > 0)
            Reader.search(q, panel.matchCase, panel.wholeWord)
    }

    function escapeHtml(s) {
        return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }
    function escapeRegExp(s) {
        return String(s).replace(/[.*+?^${}()|[\]\\]/g, "\\$&")
    }
    // Context with every occurrence of the query wrapped in bold accent.
    function emphasised(context, query) {
        const text = String(context || "").replace(/\s+/g, " ")
        if (!query || query.length === 0)
            return escapeHtml(text)
        const re = new RegExp(escapeRegExp(query), panel.matchCase ? "g" : "gi")
        let out = ""
        let last = 0
        let m
        while ((m = re.exec(text)) !== null) {
            out += escapeHtml(text.substring(last, m.index))
            out += "<b><font color=\"" + Theme.accentInk + "\">" + escapeHtml(m[0]) + "</font></b>"
            last = m.index + m[0].length
            if (m[0].length === 0)
                re.lastIndex += 1
        }
        out += escapeHtml(text.substring(last))
        return out
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.spacingM
        spacing: Theme.spacingS

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingS
            Text {
                Layout.fillWidth: true
                text: qsTr("Search")
                font.family: Theme.serifFamily
                font.pixelSize: Theme.fontXL
                color: Theme.textPrimary
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            IconButton {
                iconName: "close"
                iconSize: 15
                buttonSize: 30
                toolTip: qsTr("Close search")
                onClicked: panel.closeRequested()
            }
        }

        FlxSearchField {
            id: field
            Layout.fillWidth: true
            placeholderText: qsTr("Find in this book")
            accessibleName: qsTr("Search text")
            text: Reader.searchQuery
            onAccepted: panel.runSearch()
            onCleared: Reader.clearSearch()
            Keys.onEscapePressed: (event) => {
                event.accepted = true
                panel.closeRequested()
            }
            Keys.onDownPressed: Reader.nextResult()
            Keys.onUpPressed: Reader.previousResult()
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingS

            FlxButton {
                text: qsTr("Match case")
                compact: true
                variant: panel.matchCase ? "primary" : "secondary"
                Accessible.role: Accessible.CheckBox
                Accessible.checkable: true
                Accessible.checked: panel.matchCase
                onClicked: {
                    panel.matchCase = !panel.matchCase
                    panel.rerun()
                }
            }
            FlxButton {
                text: qsTr("Whole words")
                compact: true
                variant: panel.wholeWord ? "primary" : "secondary"
                Accessible.role: Accessible.CheckBox
                Accessible.checkable: true
                Accessible.checked: panel.wholeWord
                onClicked: {
                    panel.wholeWord = !panel.wholeWord
                    panel.rerun()
                }
            }
            Item { Layout.fillWidth: true }
        }

        // Status: progress, count, previous / next
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.spacingXS
            spacing: Theme.spacingXS

            Text {
                Layout.fillWidth: true
                text: {
                    const n = Reader.searchResults.count
                    if (Reader.searchQuery.length === 0)
                        return qsTr("Type a word or phrase and press Enter")
                    if (Reader.searching)
                        return n > 0 ? qsTr("Searching… %1 found").arg(n)
                                     : qsTr("Searching… %1").arg(UiState.percentText(Reader.searchProgress))
                    if (n === 0)
                        return qsTr("No results for “%1”").arg(Reader.searchQuery)
                    if (Reader.currentSearchIndex >= 0)
                        return qsTr("%1 of %2 results").arg(Reader.currentSearchIndex + 1).arg(n)
                    return n === 1 ? qsTr("1 result") : qsTr("%1 results").arg(n)
                }
                font.family: Theme.uiFamily
                font.pixelSize: Theme.fontM
                color: Theme.textSecondary
                elide: Text.ElideRight
                textFormat: Text.PlainText
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            IconButton {
                iconName: "chevron-up"
                iconSize: 16
                buttonSize: 30
                toolTip: qsTr("Previous result")
                enabled: Reader.searchResults.count > 0
                onClicked: Reader.previousResult()
            }
            IconButton {
                iconName: "chevron-down"
                iconSize: 16
                buttonSize: 30
                toolTip: qsTr("Next result")
                enabled: Reader.searchResults.count > 0
                onClicked: Reader.nextResult()
            }
        }

        ThinProgressBar {
            Layout.fillWidth: true
            visible: Reader.searching
            progress: Reader.searchProgress
        }

        ListView {
            id: results
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: Reader.searchResults
            clip: true
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            currentIndex: Reader.currentSearchIndex
            highlightFollowsCurrentItem: false
            keyNavigationEnabled: false

            Accessible.role: Accessible.List
            Accessible.name: qsTr("Search results")

            ScrollBar.vertical: FlxScrollBar {}

            onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)

            delegate: AbstractButton {
                id: hit
                required property int index
                required property int page
                required property string context

                readonly property bool current: index === Reader.currentSearchIndex

                width: ListView.view.width
                implicitHeight: column.implicitHeight + 16
                hoverEnabled: true
                focusPolicy: Qt.StrongFocus
                padding: 8
                leftPadding: Theme.spacingS + 4

                Accessible.role: Accessible.ListItem
                Accessible.name: qsTr("Page %1: %2").arg(page + 1).arg(context)

                onClicked: Reader.goToResult(index)

                background: Rectangle {
                    radius: Theme.radiusS
                    color: hit.current ? Theme.accentSoft
                         : hit.down ? Theme.pressOverlay
                         : hit.hovered ? Theme.hoverOverlay : "transparent"
                    Rectangle {
                        visible: hit.current
                        width: 3
                        height: parent.height - 12
                        radius: 1.5
                        anchors.left: parent.left
                        anchors.leftMargin: 3
                        anchors.verticalCenter: parent.verticalCenter
                        color: Theme.accent
                    }
                    FocusRing {
                        shown: hit.visualFocus
                        parentRadius: parent.radius
                    }
                }

                contentItem: ColumnLayout {
                    id: column
                    spacing: 2
                    Text {
                        text: qsTr("Page %1").arg(hit.page + 1)
                        font.family: Theme.uiFamily
                        font.pixelSize: Theme.fontXS
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.4
                        color: Theme.textMuted
                    }
                    Text {
                        Layout.fillWidth: true
                        text: panel.emphasised(hit.context, Reader.searchQuery)
                        textFormat: Text.StyledText
                        font.family: Theme.uiFamily
                        font.pixelSize: Theme.fontM
                        color: Theme.textPrimary
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                        lineHeight: 1.15
                    }
                }
            }
        }
    }
}
