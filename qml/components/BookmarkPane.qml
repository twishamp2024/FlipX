pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import FlipX.Backend

// Bookmarks of the open book: click to jump, rename inline (double click or
// the edit button; Enter saves, Escape cancels), delete. "Add bookmark"
// bookmarks the current page.
FocusScope {
    id: pane

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.spacingS
        spacing: Theme.spacingS

        FlxButton {
            Layout.fillWidth: true
            text: Reader.currentPageBookmarked ? qsTr("This page is bookmarked") : qsTr("Add bookmark")
            iconName: Reader.currentPageBookmarked ? "bookmark-filled" : "plus"
            variant: "secondary"
            enabled: Reader.documentOpen && !Reader.currentPageBookmarked
            toolTip: qsTr("Bookmark page %1").arg(Reader.currentPage + 1)
            onClicked: Reader.addBookmark(Reader.currentPage, "")
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: Reader.bookmarks
            clip: true
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true

            Accessible.role: Accessible.List
            Accessible.name: qsTr("Bookmarks")

            ScrollBar.vertical: FlxScrollBar {}

            delegate: AbstractButton {
                id: row
                required property int index
                required property var bookmarkId
                required property int page
                required property string title

                property bool editing: false
                readonly property bool current: page === Reader.firstVisiblePage || page === Reader.secondVisiblePage

                function startEdit() {
                    editing = true
                    editor.text = title
                    editor.forceActiveFocus()
                    editor.selectAll()
                }
                function finishEdit(save) {
                    if (!editing)
                        return
                    editing = false
                    const name = editor.text.trim()
                    if (save && name.length > 0 && name !== title)
                        Reader.renameBookmark(bookmarkId, name)
                }

                width: ListView.view.width
                implicitHeight: 52
                hoverEnabled: true
                focusPolicy: Qt.StrongFocus
                leftPadding: Theme.spacingS
                rightPadding: 4

                Accessible.role: Accessible.ListItem
                Accessible.name: qsTr("%1, page %2").arg(title).arg(page + 1)

                onClicked: if (!editing) Reader.goToPage(page, true)
                onDoubleClicked: startEdit()
                Keys.onPressed: (event) => {
                    if (event.key === Qt.Key_F2) {
                        row.startEdit()
                        event.accepted = true
                    } else if (event.key === Qt.Key_Delete && !row.editing) {
                        Reader.removeBookmark(row.bookmarkId)
                        event.accepted = true
                    }
                }

                background: Rectangle {
                    radius: Theme.radiusS
                    color: row.current ? Theme.accentSoft
                         : row.hovered ? Theme.hoverOverlay : "transparent"
                    FocusRing {
                        shown: row.visualFocus
                        parentRadius: parent.radius
                    }
                }

                contentItem: RowLayout {
                    spacing: Theme.spacingS

                    Icon {
                        name: "bookmark-filled"
                        size: 16
                        color: Theme.accentInk
                        Layout.alignment: Qt.AlignVCenter
                    }

                    ColumnLayout {
                        spacing: 0
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignVCenter

                        Text {
                            visible: !row.editing
                            Layout.fillWidth: true
                            text: row.title.length > 0 ? row.title : qsTr("Page %1").arg(row.page + 1)
                            font.family: Theme.uiFamily
                            font.pixelSize: Theme.fontBase
                            color: Theme.textPrimary
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                        }
                        FlxTextField {
                            id: editor
                            visible: row.editing
                            Layout.fillWidth: true
                            implicitHeight: Theme.controlHeight - 6
                            accessibleName: qsTr("Bookmark name")
                            maximumLength: 200
                            onAccepted: row.finishEdit(true)
                            onActiveFocusChanged: if (!activeFocus) row.finishEdit(true)
                            Keys.onEscapePressed: (event) => {
                                row.finishEdit(false)
                                event.accepted = true
                            }
                        }
                        Text {
                            text: qsTr("Page %1").arg(row.page + 1)
                            font.family: Theme.uiFamily
                            font.pixelSize: Theme.fontS
                            color: Theme.textMuted
                        }
                    }

                    IconButton {
                        iconName: "edit"
                        iconSize: 15
                        buttonSize: 28
                        toolTip: qsTr("Rename")
                        opacity: row.hovered || row.visualFocus || hovered ? 1 : 0
                        onClicked: row.startEdit()
                    }
                    IconButton {
                        iconName: "trash"
                        iconSize: 15
                        buttonSize: 28
                        toolTip: qsTr("Delete bookmark")
                        opacity: row.hovered || row.visualFocus || hovered ? 1 : 0
                        onClicked: Reader.removeBookmark(row.bookmarkId)
                    }
                }
            }
        }
    }

    EmptyState {
        anchors.fill: parent
        anchors.topMargin: 60
        visible: Reader.bookmarks.count === 0
        iconName: "bookmark"
        headline: qsTr("No bookmarks yet")
        hint: qsTr("Bookmark a page to come back to it later.")
        scale: 0.8
    }
}
