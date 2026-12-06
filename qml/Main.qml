import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Window
import FlipX.Backend

// Application window: hosts the three screens (library, reader, settings),
// the global keyboard shortcuts, full-screen handling, application-level
// dialogs (password, external links, open failures) and notices (toasts,
// database / graphics banners).
//
// Screens stay instantiated while hidden so the reader keeps its panels,
// scroll position and render state when the user peeks at the settings.
ApplicationWindow {
    id: win

    width: 1320
    height: 860
    minimumWidth: 820
    minimumHeight: 560
    visible: true
    color: Theme.background
    title: currentScreen === "reader" && Reader.documentOpen && Reader.title.length > 0
           ? qsTr("%1 — FlipX").arg(Reader.title) : qsTr("FlipX")

    // "library" | "reader" | "settings"
    property string currentScreen: "library"
    // Screen the settings page returns to.
    property string settingsReturnScreen: "library"
    readonly property bool fullscreen: visibility === Window.FullScreen
    property int visibilityBeforeFullscreen: Window.Windowed
    property bool graphicsNoticeDismissed: false
    property bool databaseNoticeDismissed: false

    readonly property bool readerActive: currentScreen === "reader" && Reader.documentOpen
    // Global shortcuts step aside while a dialog or menu owns the keyboard.
    readonly property bool shortcutsEnabled: !UiState.popupOpen
    // Application shortcuts win over plain key handling, so keys that
    // focused controls use themselves are only global when those controls
    // do not have the focus.
    readonly property bool textInputFocused: activeFocusItem instanceof TextInput
                                             || activeFocusItem instanceof TextEdit
    readonly property bool buttonFocused: activeFocusItem instanceof AbstractButton

    // ---- navigation between screens ------------------------------------------
    function showScreen(name) {
        if (name !== "library" && name !== "reader" && name !== "settings")
            return
        if (name === "reader" && !Reader.documentOpen && !Reader.loading && !App.openingFile)
            name = "library"
        if (name === "settings" && currentScreen !== "settings")
            settingsReturnScreen = currentScreen
        if (name !== "reader" && fullscreen && !App.captureMode)
            setFullscreen(false)
        currentScreen = name
        const screen = screenItem(name)
        if (screen)
            screen.forceActiveFocus()
    }

    function screenItem(name) {
        return name === "reader" ? readerScreen : name === "settings" ? settingsScreen : libraryScreen
    }

    function openSettings() { showScreen("settings") }

    function leaveSettings() {
        showScreen(settingsReturnScreen === "reader" && Reader.documentOpen ? "reader" : "library")
    }

    // Back from the reader closes the book (the position is saved) and
    // returns to the library, where it appears under "Continue reading".
    function closeBook() {
        showScreen("library")
        Reader.close()
    }

    function setFullscreen(on) {
        if (on === fullscreen)
            return
        if (on) {
            visibilityBeforeFullscreen = visibility === Window.Maximized ? Window.Maximized : Window.Windowed
            showFullScreen()
        } else if (visibilityBeforeFullscreen === Window.Maximized) {
            showMaximized()
        } else {
            showNormal()
        }
    }

    function toggleFullscreen() { setFullscreen(!fullscreen) }

    function handleEscape() {
        if (UiState.popupOpen)
            return
        const screen = screenItem(currentScreen)
        if (screen && screen.handleEscape && screen.handleEscape())
            return
        if (fullscreen)
            setFullscreen(false)
    }

    function openPdf() {
        if (!UiState.popupOpen)
            openDialog.open()
    }

    // ---- backend wiring --------------------------------------------------------
    Connections {
        target: App
        function onRequestScreen(name) { win.showScreen(name) }
    }

    Connections {
        target: Reader
        function onDocumentOpened() { win.showScreen("reader") }
        function onDocumentClosed() {
            if (win.currentScreen === "reader")
                win.showScreen("library")
        }
        function onOpenFailed(message) {
            if (win.currentScreen === "reader" && !Reader.documentOpen)
                win.showScreen("library")
            if (App.captureMode)
                return
            openFailedDialog.message = message && message.length > 0
                    ? message : qsTr("The file could not be read as a PDF document.")
            openFailedDialog.open()
        }
        function onPasswordRequested(previousAttemptWrong) {
            passwordDialog.ask(previousAttemptWrong)
        }
        function onExternalLinkRequested(uri) {
            externalLinkDialog.ask(uri)
        }
        function onNotify(message) { UiState.toast(message, "info") }
    }

    // ---- layout ----------------------------------------------------------------
    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Banner {
            Layout.fillWidth: true
            shown: App.databaseError.length > 0 && !win.databaseNoticeDismissed && !win.fullscreen
            kind: "error"
            title: qsTr("Your library could not be opened")
            message: qsTr("FlipX is running without saving your library, bookmarks or settings. %1")
                     .arg(App.databaseError)
            onDismissed: win.databaseNoticeDismissed = true
        }

        Banner {
            Layout.fillWidth: true
            shown: !Platform.hardwareAccelerated && !win.graphicsNoticeDismissed && !win.fullscreen
                   && !App.captureMode
            kind: "info"
            title: qsTr("Page-turn animation is off")
            message: Platform.graphicsError.length > 0
                     ? qsTr("Hardware graphics are not available (%1). Pages change instantly.")
                       .arg(Platform.graphicsError)
                     : qsTr("Hardware graphics are not available. Pages change instantly.")
            onDismissed: win.graphicsNoticeDismissed = true
        }

        Item {
            id: screens
            Layout.fillWidth: true
            Layout.fillHeight: true

            LibraryScreen {
                id: libraryScreen
                anchors.fill: parent
                visible: win.currentScreen === "library"
                focus: visible
                onSettingsRequested: win.openSettings()
            }

            ReaderScreen {
                id: readerScreen
                anchors.fill: parent
                visible: win.currentScreen === "reader"
                focus: visible
                fullscreen: win.fullscreen
                onBackRequested: win.closeBook()
                onSettingsRequested: win.openSettings()
                onFullscreenToggled: win.toggleFullscreen()
            }

            SettingsScreen {
                id: settingsScreen
                anchors.fill: parent
                visible: win.currentScreen === "settings"
                focus: visible
                onBackRequested: win.leaveSettings()
            }
        }
    }

    ToastHost {
        anchors.fill: parent
        z: 100
    }

    // ---- dialogs ---------------------------------------------------------------
    FileDialog {
        id: openDialog
        title: qsTr("Open a PDF")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("PDF documents (*.pdf)"), qsTr("All files (*)")]
        onAccepted: App.openFile(selectedFile)
    }

    PasswordDialog { id: passwordDialog }

    ExternalLinkDialog { id: externalLinkDialog }

    FlxMessageDialog {
        id: openFailedDialog
        title: qsTr("This PDF can't be opened")
        iconName: "warning"
        iconColor: Theme.danger
    }

    // ---- shortcuts -------------------------------------------------------------
    // Sequences come from the user's shortcut settings; UiState.shortcutFor()
    // re-evaluates when they are edited. Text fields keep their own editing
    // keys (arrows, Backspace) through Qt's shortcut-override handling.
    Shortcut {
        sequence: UiState.shortcutFor("open")
        enabled: win.shortcutsEnabled
        onActivated: win.openPdf()
    }
    Shortcut {
        sequence: UiState.shortcutFor("search")
        enabled: win.shortcutsEnabled && win.currentScreen !== "settings"
        onActivated: {
            if (win.readerActive)
                readerScreen.openSearch()
            else if (win.currentScreen === "library")
                libraryScreen.focusSearch()
        }
    }
    Shortcut {
        sequence: UiState.shortcutFor("bookmark")
        enabled: win.shortcutsEnabled && win.readerActive
        onActivated: {
            const wasBookmarked = Reader.currentPageBookmarked
            Reader.toggleBookmark()
            if (Reader.currentPageBookmarked !== wasBookmarked)
                UiState.toast(Reader.currentPageBookmarked ? qsTr("Bookmark added") : qsTr("Bookmark removed"),
                              "success")
        }
    }
    Shortcut {
        sequences: [UiState.shortcutFor("zoomIn"), StandardKey.ZoomIn, "Ctrl+="]
        enabled: win.shortcutsEnabled && win.readerActive
        onActivated: readerScreen.zoomIn()
    }
    Shortcut {
        sequences: [UiState.shortcutFor("zoomOut"), StandardKey.ZoomOut]
        enabled: win.shortcutsEnabled && win.readerActive
        onActivated: readerScreen.zoomOut()
    }
    Shortcut {
        sequences: [UiState.shortcutFor("previousPage"), "PgUp", "Backspace"]
        enabled: win.shortcutsEnabled && win.readerActive
        onActivated: Reader.previous()
    }
    Shortcut {
        sequences: [UiState.shortcutFor("nextPage"), "PgDown"]
        enabled: win.shortcutsEnabled && win.readerActive
        onActivated: Reader.next()
    }
    Shortcut {
        // Space keeps its usual meaning on a focused button or switch.
        sequence: "Space"
        enabled: win.shortcutsEnabled && win.readerActive && !win.buttonFocused
        onActivated: Reader.next()
    }
    Shortcut {
        sequence: UiState.shortcutFor("firstPage")
        enabled: win.shortcutsEnabled && win.readerActive
        onActivated: Reader.first()
    }
    Shortcut {
        sequence: UiState.shortcutFor("lastPage")
        enabled: win.shortcutsEnabled && win.readerActive
        onActivated: Reader.last()
    }
    Shortcut {
        sequence: UiState.shortcutFor("fullscreen")
        enabled: win.shortcutsEnabled
        onActivated: win.toggleFullscreen()
    }
    Shortcut {
        sequence: UiState.shortcutFor("escape")
        // Popups close themselves on Escape; text fields use it to revert or
        // clear their own content first.
        enabled: win.shortcutsEnabled && !win.textInputFocused
        onActivated: win.handleEscape()
    }
    Shortcut {
        sequence: UiState.shortcutFor("toggleLayout")
        enabled: win.shortcutsEnabled && win.readerActive
        onActivated: Reader.toggleDoublePage()
    }
    Shortcut {
        sequence: UiState.shortcutFor("thumbnails")
        enabled: win.shortcutsEnabled && win.readerActive
        onActivated: readerScreen.showLeftPanel("thumbnails")
    }
    Shortcut {
        sequence: UiState.shortcutFor("contents")
        enabled: win.shortcutsEnabled && win.readerActive
        onActivated: readerScreen.showLeftPanel("contents")
    }

    Component.onCompleted: libraryScreen.forceActiveFocus()
}
