pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import FlipX.Backend

// The library: header (wordmark, search, sort, view toggle, import,
// settings), "Continue reading" shelf, the book grid / list, empty states,
// drag-and-drop import and per-book actions.
FocusScope {
    id: screen

    signal settingsRequested()

    component HeaderText: Text {
        font.family: Theme.uiFamily
        font.pixelSize: Theme.fontXS
        font.weight: Font.DemiBold
        font.letterSpacing: 0.6
        font.capitalization: Font.AllUppercase
        color: Theme.textMuted
        horizontalAlignment: Text.AlignRight
    }

    readonly property bool gridMode: Settings.libraryView !== "list"
    readonly property bool libraryEmpty: Library.totalCount === 0
    readonly property bool searching: Library.searchText.length > 0
    readonly property bool showShelf: !searching && Recent.count > 0 && !libraryEmpty

    // Escape handling requested by Main (returns true when consumed).
    function handleEscape() {
        if (searchField.text.length > 0 || searchField.activeFocus) {
            searchField.text = ""
            Library.searchText = ""
            searchField.focus = false
            return true
        }
        return false
    }
    function focusSearch() {
        searchField.forceActiveFocus()
        searchField.selectAll()
    }
    function openImportDialog() { importDialog.open() }

    // ---- book actions ----------------------------------------------------------
    property var menuBook: ({})

    function openBook(book) {
        if (!book || book.libraryId === undefined)
            return
        if (book.fileExists === false) {
            missingDialog.book = book
            missingDialog.open()
            return
        }
        Reader.openDocument(book.libraryId)
    }
    function showMenu(book, anchorItem, x, y) {
        menuBook = book
        bookMenu.popup(anchorItem, x, y)
    }
    function locate(book) {
        locateDialog.book = book
        locateDialog.open()
    }
    function snapshot(model) {
        // Plain copy of the delegate's model roles (the delegate may be
        // destroyed or reused while a menu or dialog is open).
        return {
            libraryId: model.libraryId,
            title: model.title,
            fileName: model.fileName,
            filePath: model.filePath,
            fileExists: model.fileExists
        }
    }

    Component.onCompleted: {
        if (Library.sortMode !== Settings.librarySort)
            Library.sortMode = Settings.librarySort
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.background
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---- header -------------------------------------------------------
        Item {
            Layout.fillWidth: true
            implicitHeight: Theme.toolbarHeight + Theme.spacingL

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.spacingXL
                anchors.rightMargin: Theme.spacingXL
                spacing: Theme.spacingM

                Icon {
                    name: "logo"
                    size: 28
                    color: Theme.accentInk
                    Layout.alignment: Qt.AlignVCenter
                }
                Text {
                    text: "FlipX"
                    font.family: Theme.serifFamily
                    font.pixelSize: Theme.fontXL + 4
                    font.weight: Font.DemiBold
                    font.letterSpacing: 0.3
                    color: Theme.textPrimary
                    Layout.alignment: Qt.AlignVCenter
                    Accessible.role: Accessible.Heading
                    Accessible.name: qsTr("FlipX library")
                }

                Item { Layout.fillWidth: true; Layout.minimumWidth: Theme.spacingM }

                FlxSearchField {
                    id: searchField
                    Layout.preferredWidth: Math.min(320, Math.max(180, screen.width * 0.26))
                    placeholderText: qsTr("Search title or author")
                    accessibleName: qsTr("Search the library")
                    text: Library.searchText
                    onTextEdited: Library.searchText = text
                    onCleared: Library.searchText = ""
                    Keys.onDownPressed: books.forceActiveFocus()
                }

                IconButton {
                    id: sortButton
                    iconName: "sort"
                    toolTip: qsTr("Sort books")
                    onClicked: sortMenu.popup(sortButton, 0, sortButton.height + 4)

                    FlxMenu {
                        id: sortMenu
                        Instantiator {
                            onObjectAdded: (index, object) => sortMenu.insertItem(index, object)
                            onObjectRemoved: (index, object) => sortMenu.removeItem(object)
                            model: [
                                { value: "recent", label: qsTr("Recently read") },
                                { value: "title", label: qsTr("Title") },
                                { value: "author", label: qsTr("Author") },
                                { value: "added", label: qsTr("Date added") }
                            ]
                            delegate: FlxMenuItem {
                                required property var modelData
                                text: modelData.label
                                selectable: true
                                selected: Settings.librarySort === modelData.value
                                onTriggered: {
                                    Settings.librarySort = modelData.value
                                    Library.sortMode = modelData.value
                                }
                            }
                        }
                    }
                }

                SegmentedControl {
                    iconOnly: true
                    accessibleName: qsTr("Library view")
                    currentValue: screen.gridMode ? "grid" : "list"
                    options: [
                        { value: "grid", icon: "grid", toolTip: qsTr("Grid") },
                        { value: "list", icon: "list", toolTip: qsTr("List") }
                    ]
                    onActivated: (value) => Settings.libraryView = value
                }

                FlxButton {
                    text: qsTr("Import")
                    iconName: "import"
                    variant: "primary"
                    toolTip: qsTr("Add PDF files to your library")
                    onClicked: importDialog.open()
                }

                IconButton {
                    iconName: "settings"
                    toolTip: qsTr("Settings")
                    onClicked: screen.settingsRequested()
                }
            }

            // import progress
            ThinProgressBar {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 2
                visible: Importer.busy
                indeterminate: true
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: Theme.border
        }

        // ---- import status line ----------------------------------------------
        Item {
            Layout.fillWidth: true
            implicitHeight: Importer.busy || App.openingFile ? 34 : 0
            clip: true
            Behavior on implicitHeight { NumberAnimation { duration: Theme.durationNormal } }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.spacingXL
                spacing: Theme.spacingS
                LoadingIndicator {
                    implicitWidth: 16
                    implicitHeight: 16
                    running: Importer.busy || App.openingFile
                }
                Text {
                    Layout.fillWidth: true
                    text: Importer.pending > 0
                          ? qsTr("Adding books to your library… %1 waiting").arg(Importer.pending)
                          : qsTr("Adding to your library…")
                    font.family: Theme.uiFamily
                    font.pixelSize: Theme.fontM
                    color: Theme.textSecondary
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                }
            }
        }

        // ---- content ------------------------------------------------------------
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            EmptyState {
                anchors.fill: parent
                visible: screen.libraryEmpty
                iconName: "logo"
                headline: qsTr("Your shelf is empty")
                hint: qsTr("Import PDF books, or drop files and folders anywhere in this window. FlipX keeps everything on this computer.")
                actionText: qsTr("Import PDFs")
                actionIcon: "import"
                busy: Importer.busy
                onActionTriggered: importDialog.open()
            }

            EmptyState {
                anchors.fill: parent
                visible: !screen.libraryEmpty && screen.searching && Library.count === 0
                iconName: "search"
                headline: qsTr("No books match “%1”").arg(Library.searchText)
                hint: qsTr("Try a different title or author.")
                secondaryText: qsTr("Clear search")
                onSecondaryTriggered: {
                    searchField.text = ""
                    Library.searchText = ""
                }
            }

            GridView {
                id: books
                anchors.fill: parent
                visible: !screen.libraryEmpty && Library.count > 0
                model: Library
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                activeFocusOnTab: true
                keyNavigationEnabled: true
                cacheBuffer: 800

                readonly property real sideMargin: Theme.spacingXL
                readonly property real usableWidth: Math.max(1, width - 2 * sideMargin)
                readonly property int columns: screen.gridMode ? Math.max(2, Math.floor(usableWidth / 184)) : 1
                readonly property real coverWidth: screen.gridMode ? usableWidth / columns - Theme.spacingXL : usableWidth

                leftMargin: sideMargin
                rightMargin: sideMargin
                bottomMargin: Theme.spacingXXL
                cellWidth: screen.gridMode ? usableWidth / columns : usableWidth
                cellHeight: screen.gridMode ? Math.round(coverWidth * 1.42) + 116 : 68

                Accessible.role: Accessible.List
                Accessible.name: qsTr("Books")

                ScrollBar.vertical: FlxScrollBar {}

                header: Column {
                    width: books.usableWidth
                    spacing: 0
                    topPadding: Theme.spacingXL

                    // Continue reading shelf
                    Column {
                        visible: screen.showShelf
                        width: parent.width
                        spacing: Theme.spacingM
                        bottomPadding: Theme.spacingXL

                        Text {
                            text: qsTr("Continue reading")
                            font.family: Theme.serifFamily
                            font.pixelSize: Theme.fontXL + 2
                            color: Theme.textPrimary
                            Accessible.role: Accessible.Heading
                            Accessible.name: text
                        }
                        ListView {
                            id: shelf
                            width: parent.width
                            height: 172
                            orientation: ListView.Horizontal
                            model: screen.showShelf ? Recent : null
                            spacing: Theme.spacingL
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            activeFocusOnTab: true
                            leftMargin: 4
                            rightMargin: 4
                            Accessible.role: Accessible.List
                            Accessible.name: qsTr("Continue reading")
                            ScrollBar.horizontal: FlxScrollBar {}

                            delegate: ContinueReadingCard {
                                id: recentCard
                                required property var model
                                width: Math.min(360, Math.max(300, shelf.width / 3 - Theme.spacingL))
                                height: 164
                                y: 2
                                book: model
                                onOpenRequested: screen.openBook(screen.snapshot(recentCard.model))
                                onMenuRequested: (anchorItem, x, y) => screen.showMenu(screen.snapshot(recentCard.model), anchorItem, x, y)
                            }
                        }
                    }

                    // Library heading
                    RowLayout {
                        width: parent.width
                        spacing: Theme.spacingS
                        Text {
                            text: screen.searching ? qsTr("Search results") : qsTr("Your library")
                            font.family: Theme.serifFamily
                            font.pixelSize: Theme.fontXL + 2
                            color: Theme.textPrimary
                            Accessible.role: Accessible.Heading
                            Accessible.name: text
                        }
                        Text {
                            text: screen.searching ? qsTr("%1 of %2").arg(Library.count).arg(UiState.booksText(Library.totalCount))
                                                   : UiState.booksText(Library.totalCount)
                            font.family: Theme.uiFamily
                            font.pixelSize: Theme.fontM
                            color: Theme.textMuted
                            Layout.alignment: Qt.AlignBaseline
                            Layout.leftMargin: Theme.spacingS
                        }
                        Item { Layout.fillWidth: true }
                    }

                    // List column headers
                    RowLayout {
                        id: listHeader
                        visible: !screen.gridMode
                        width: parent.width
                        height: visible ? 36 : 0
                        spacing: Theme.spacingL
                        readonly property bool compactColumns: books.usableWidth < 820
                        HeaderText {
                            text: qsTr("Title")
                            horizontalAlignment: Text.AlignLeft
                            Layout.fillWidth: true
                            Layout.leftMargin: Theme.spacingM + 34 + Theme.spacingL
                        }
                        HeaderText { text: qsTr("Pages"); Layout.preferredWidth: 70 }
                        HeaderText { visible: !listHeader.compactColumns; text: qsTr("Size"); Layout.preferredWidth: 80 }
                        HeaderText { text: qsTr("Progress"); Layout.preferredWidth: 130 }
                        HeaderText { visible: !listHeader.compactColumns; text: qsTr("Last opened"); Layout.preferredWidth: 110 }
                        Item { Layout.preferredWidth: 30 + Theme.spacingS }
                    }

                    Item { width: 1; height: screen.gridMode ? Theme.spacingL : Theme.spacingXS }
                }

                delegate: Item {
                    id: cell
                    required property var model
                    required property int index

                    width: books.cellWidth
                    height: books.cellHeight

                    BookCard {
                        visible: screen.gridMode
                        enabled: visible
                        x: Theme.spacingXL / 2
                        y: Theme.spacingS
                        width: books.coverWidth
                        height: cell.height - Theme.spacingS
                        book: cell.model
                        focus: screen.gridMode && cell.GridView.isCurrentItem
                        onOpenRequested: screen.openBook(screen.snapshot(cell.model))
                        onMenuRequested: (anchorItem, x, y) => screen.showMenu(screen.snapshot(cell.model), anchorItem, x, y)
                    }
                    BookListRow {
                        visible: !screen.gridMode
                        enabled: visible
                        width: cell.width
                        height: 64
                        y: 2
                        book: cell.model
                        alternate: cell.index % 2 === 1
                        compactColumns: books.usableWidth < 820
                        focus: !screen.gridMode && cell.GridView.isCurrentItem
                        onOpenRequested: screen.openBook(screen.snapshot(cell.model))
                        onMenuRequested: (anchorItem, x, y) => screen.showMenu(screen.snapshot(cell.model), anchorItem, x, y)
                    }
                }
            }
        }
    }

    // ---- drag and drop ------------------------------------------------------------
    DropArea {
        id: dropArea
        anchors.fill: parent
        property bool acceptable: false
        onEntered: (drag) => {
            acceptable = drag.hasUrls && Importer.canImport(drag.urls)
            drag.accepted = acceptable
        }
        onExited: acceptable = false
        onDropped: (drop) => {
            const ok = acceptable && drop.hasUrls
            acceptable = false
            if (ok) {
                Importer.importUrls(drop.urls)
                drop.acceptProposedAction()
            }
        }
    }
    DropOverlay {
        anchors.fill: parent
        active: dropArea.containsDrag && dropArea.acceptable
    }

    // ---- menus & dialogs ------------------------------------------------------------
    FlxMenu {
        id: bookMenu
        FlxMenuItem {
            text: qsTr("Open")
            iconName: "book"
            enabled: screen.menuBook.fileExists !== false
            onTriggered: screen.openBook(screen.menuBook)
        }
        FlxMenuItem {
            text: qsTr("Show in folder")
            iconName: "folder"
            enabled: screen.menuBook.fileExists !== false
            onTriggered: Platform.revealInFileManager(screen.menuBook.filePath)
        }
        FlxMenuItem {
            visible: screen.menuBook.fileExists === false
            text: qsTr("Locate file…")
            iconName: "file-missing"
            onTriggered: screen.locate(screen.menuBook)
        }
        FlxMenuSeparator {}
        FlxMenuItem {
            text: qsTr("Remove from library")
            iconName: "trash"
            danger: true
            onTriggered: {
                removeDialog.book = screen.menuBook
                removeDialog.open()
            }
        }
    }

    ConfirmDialog {
        id: removeDialog
        property var book: ({})
        title: qsTr("Remove “%1”?").arg(book.title || book.fileName || qsTr("this book"))
        message: qsTr("The book is removed from your library together with its reading progress and bookmarks. The PDF file itself will not be deleted.")
        iconName: "trash"
        iconColor: Theme.danger
        confirmText: qsTr("Remove")
        destructive: true
        onConfirmed: {
            if (Library.remove(book.libraryId))
                UiState.toast(qsTr("Removed from your library"), "success")
            else
                UiState.toast(qsTr("The book could not be removed."), "error")
        }
    }

    ConfirmDialog {
        id: missingDialog
        property var book: ({})
        title: qsTr("Can’t find this book")
        message: qsTr("“%1” is no longer at\n%2\n\nIf you moved or renamed it, locate the file to keep your progress and bookmarks.")
                 .arg(book.title || book.fileName || "").arg(book.filePath || "")
        iconName: "file-missing"
        iconColor: Theme.warning
        confirmText: qsTr("Locate file…")
        onConfirmed: screen.locate(book)
    }

    FileDialog {
        id: importDialog
        title: qsTr("Import PDF books")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("PDF documents (*.pdf)"), qsTr("All files (*)")]
        onAccepted: Importer.importUrls(selectedFiles)
    }

    FileDialog {
        id: locateDialog
        property var book: ({})
        title: qsTr("Locate “%1”").arg(book.title || book.fileName || "")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("PDF documents (*.pdf)"), qsTr("All files (*)")]
        onAccepted: {
            const error = Library.locate(book.libraryId, selectedFile)
            if (error.length > 0)
                UiState.toast(error, "error")
            else
                UiState.toast(qsTr("Book found again"), "success")
        }
    }
}
